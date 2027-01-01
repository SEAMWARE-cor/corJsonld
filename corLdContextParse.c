//
// FILE            corLdContextParse.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdint.h>                                  // uint64_t
#include <stdio.h>                                   // snprintf
#include <stdbool.h>                                 // bool, true, false
#include <string.h>                                  // strcmp, strlen

#include "corAlloc/corAlloc.h"                       // corAlloc
#include "corAlloc/corAllocStrdup.h"                 // corAllocStrdup
#include "corAlloc/CorAlloc.h"                       // CorAlloc
#include "corTree/CorNode.h"                         // CorNode, CorValueType
#include "corTree/corTreeLookup.h"                   // corTreeLookup
#include "corHash/corHash.h"                         // corHashTableCreate, corHashItemAdd, corHashItemLookup
#include "corJsonld/CorLdItem.h"                       // CorLdItem
#include "corJsonld/CorLdContext.h"                     // CorLdContext
#include "corJsonld/corLdTraceLevels.h"                // CorLdTContextParse
#include "corJsonld/corLdExpand.h"                     // contextItemLookup, corLdAlreadyExpanded, corLdKeywordIs
#include "corJsonld/corLdInit.h"                       // CorLdErrorFunction, corLdCoreContext, corLdCorePristine, corLdCorePrefixes
#include "corJsonld/corLdDownload.h"                   // corLdContextFromUrl, corLdIsCoreContextUrl
#include "corJsonld/corLdUrlResolve.h"                 // corLdUrlResolve
#include "corJsonld/corLdContextParse.h"               // Own interface



// -----------------------------------------------------------------------------
//
// corLdNameHash - djb2 hash over the short name
//
unsigned int corLdNameHash(const char* name)
{
  unsigned int hash = 5381;

  while (*name != 0)
  {
    hash = hash * 33 + (unsigned char) *name;
    ++name;
  }

  return hash;
}



// -----------------------------------------------------------------------------
//
// nameCompare -
//
static int nameCompare(const char* name, void* itemP)
{
  return strcmp(name, ((CorLdItem*) itemP)->name);
}



// -----------------------------------------------------------------------------
//
// corLdIriHash - the hash code of an IRI: the hash function of every context's valueHT, so that an IRI looked up in
// several contexts is hashed once (corHashItemLookupWithCode, corLdCompact)
//
// Eight bytes a step, each folded in with a multiply, and a final mix so the low bits (the slot, a mask of them) depend
// on all of them: an IRI is ~50 bytes, and byte at a time (djb2) it was the largest item of a query's page (6 %).
// The codes live only in memory, in the tables that cache them: the function can change from one build to the next.
//
unsigned int corLdIriHash(const char* iri)
{
  size_t   len = strlen(iri);
  uint64_t h   = 0x9e3779b97f4a7c15ULL ^ len;
  uint64_t w;

  while (len >= 8)
  {
    memcpy(&w, iri, 8);
    h    = (h ^ w) * 0xff51afd7ed558ccdULL;
    h   ^= h >> 32;
    iri += 8;
    len -= 8;
  }

  w = 0;
  memcpy(&w, iri, len);
  h  = (h ^ w) * 0xc4ceb9fe1a85ec53ULL;
  h ^= h >> 29;
  h *= 0xff51afd7ed558ccdULL;
  h ^= h >> 32;

  return (unsigned int) h;
}



// -----------------------------------------------------------------------------
//
// valueCompare -
//
static int valueCompare(const char* iri, void* itemP)
{
  return strcmp(iri, ((CorLdItem*) itemP)->id);
}



// -----------------------------------------------------------------------------
//
// corLdErrorGet - internal (corLdInit.c), as in corLdDownload.c
//
extern CorLdErrorFunction corLdErrorGet(void);



// -----------------------------------------------------------------------------
//
// corLdContextFromUrlAt - internal (corLdDownload.c): corLdContextFromUrl, 'depth' downloads down
//
extern CorLdContext* corLdContextFromUrlAt(const char* url, CorAlloc* kaP, int depth);



// -----------------------------------------------------------------------------
//
// ActiveContext - the contexts processed before the one being parsed: what its compact IRIs may refer to
//
// An array of contexts is processed in order (JSON-LD 1.1 API, § 4.1.2): the term definitions of one may use the prefixes
// of those before it - in its own array, and in the arrays around that one.
//
typedef struct ActiveContext
{
  CorLdContext*          contextP;     // the array under construction: 'contexts' of it are done
  struct ActiveContext*  outerP;
} ActiveContext;



// -----------------------------------------------------------------------------
//
// activeLookup - a term of the contexts already processed, NULL if none of them defines it
//
// NULL for a term of the core context too, when that is one of them: the ids of the core context are its short names
// (coreContextRewriteToShort), not IRIs. The caller asks the pristine one, and corLdCorePrefixes.
//
static CorLdItem* activeLookup(ActiveContext* activeP, const char* name)
{
  CorLdItem* itemP = NULL;

  while ((activeP != NULL) && (itemP == NULL))
  {
    itemP   = contextItemLookup(activeP->contextP, name);
    activeP = activeP->outerP;
  }

  if ((itemP != NULL) && ((itemP->flags & KJF_CORE_TERM) != 0))
    return NULL;

  return itemP;
}



// -----------------------------------------------------------------------------
//
// invalid - an @context member JSON-LD 1.1 does not allow (§ 9.15): 400, and NULL for the caller to return
//
static CorLdContext* invalid(const char* name, const char* what)
{
  CorLdErrorFunction errorFn = corLdErrorGet();

  if (errorFn != NULL)
  {
    char detail[512];
    snprintf(detail, sizeof(detail), "@context member '%s': %s (JSON-LD 1.1 § 9.15)", name, what);
    errorFn(400, "Invalid @context", detail);
  }

  return NULL;
}



// -----------------------------------------------------------------------------
//
// concat - two strings in one
//
static char* concat(const char* a, const char* b, CorAlloc* kaP)
{
  size_t aLen = strlen(a);
  size_t bLen = strlen(b);
  char*  outP = corAlloc(kaP, aLen + bLen + 1);

  if (outP != NULL)
  {
    memcpy(outP, a, aLen);
    memcpy(&outP[aLen], b, bLen + 1);
  }

  return outP;
}



// -----------------------------------------------------------------------------
//
// IdStatus - what itemIdExpand made of a term's IRI
//
typedef enum IdStatus
{
  IdOk,
  IdCyclic,       // the definition refers to itself, directly or through others
  IdNull,         // it refers to a term that is decoupled from any IRI
  IdNoMemory
} IdStatus;



// -----------------------------------------------------------------------------
//
// itemIdExpand - the IRI of a term, from what its definition says (JSON-LD 1.1 API, § 4.2.2 and § 5.2.2)
//
//   an IRI, a keyword     itself
//   prefix:suffix         the prefix's IRI + the suffix; without such a prefix it is an IRI of some other scheme
//   anything else         a term: its IRI - or else a name of the default vocabulary. That is also the IRI of a term that has
//                         no @id, or its own name as @id
//
// What it refers to is expanded first, wherever in the @context it is defined: 'depth' says how many definitions led
// here. 32 is far more than any @context uses, and the end of a definition that refers to itself.
//
static IdStatus itemIdExpand(CorLdContext* contextP, ActiveContext* activeP, CorLdItem* itemP, CorAlloc* kaP, int depth)
{
  const char* id = itemP->id;

  if ((id == NULL) || (corLdAlreadyExpanded(id) == true))
    return IdOk;

  if (depth > 32)
    return IdCyclic;

  const char* colonP = strchr(&id[(id[0] != 0) ? 1 : 0], ':');      // a colon first is no prefix
  const char* refId  = NULL;
  CorLdItem*  refP;

  if (colonP != NULL)
  {
    if ((colonP[1] == '/') && (colonP[2] == '/'))
      return IdOk;

    size_t prefixLen = colonP - id;
    char*  prefix    = corAlloc(kaP, prefixLen + 1);

    if (prefix == NULL)
      return IdNoMemory;

    memcpy(prefix, id, prefixLen);
    prefix[prefixLen] = 0;

    refP = (CorLdItem*) corHashItemLookup(contextP->nameHT, prefix);
    if (refP != NULL)
    {
      IdStatus status = itemIdExpand(contextP, activeP, refP, kaP, depth + 1);

      if (status != IdOk)
        return status;
    }
    else
      refP = activeLookup(activeP, prefix);

    if (refP != NULL)
      refId = refP->id;
    else
    {
      int                    prefixes;
      const CorLdCorePrefix* prefixV = corLdCorePrefixes(&prefixes);

      for (int ix = 0; ix < prefixes; ix++)
      {
        if (strcmp(prefixV[ix].name, prefix) == 0)
          refId = prefixV[ix].id;
      }
    }

    if ((refId == NULL) || (refId[0] == '@'))      // not a prefix - an alias of a keyword is none either
      return IdOk;

    itemP->id = concat(refId, &colonP[1], kaP);
    return (itemP->id != NULL) ? IdOk : IdNoMemory;
  }

  if (strcmp(id, itemP->name) != 0)
  {
    refP = (CorLdItem*) corHashItemLookup(contextP->nameHT, id);
    if (refP != NULL)
    {
      IdStatus status = itemIdExpand(contextP, activeP, refP, kaP, depth + 1);

      if (status != IdOk)
        return status;
    }
    else
      refP = activeLookup(activeP, id);

    if (refP == NULL)
      refP = contextItemLookup(corLdCorePristine(), id);

    if (refP != NULL)
    {
      itemP->id = refP->id;
      return (refP->id != NULL) ? IdOk : IdNull;
    }
  }

  //
  // The default vocabulary is the core context's, always - contextP's own only while contextP is the core, being loaded
  //
  const char* vocab = (corLdCoreVocab != NULL) ? corLdCoreVocab : contextP->vocab;

  if (vocab != NULL)
  {
    itemP->id = concat(vocab, id, kaP);
    if (itemP->id == NULL)
      return IdNoMemory;
  }

  return IdOk;
}



// -----------------------------------------------------------------------------
//
// corePrefixIs - is 'name' a prefix of the core context (ngsi-ld, geojson)?
//
static bool corePrefixIs(const char* name)
{
  int                    prefixes;
  const CorLdCorePrefix* prefixV = corLdCorePrefixes(&prefixes);

  for (int ix = 0; ix < prefixes; ix++)
  {
    if (strcmp(prefixV[ix].name, name) == 0)
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// contextFromObject - corLdContextFromObject, with the contexts before this one in its array
//
static CorLdContext* contextFromObject(CorNode* objectNode, CorAlloc* kaP, const char* url, ActiveContext* activeP)
{
  CorLdContext* contextP = (CorLdContext*) corAlloc(kaP, sizeof(CorLdContext));

  if (contextP == NULL)
    return NULL;

  memset(contextP, 0, sizeof(CorLdContext));

  contextP->nameHT  = corHashTableCreate(kaP, corLdNameHash, nameCompare, 128);
  contextP->valueHT = corHashTableCreate(kaP, corLdIriHash, valueCompare, 128);

  if (contextP->nameHT == NULL || contextP->valueHT == NULL)
    return NULL;

  if (url != NULL)
  {
    contextP->url = corAllocStrdup(kaP, url);
    contextP->id  = contextP->url;

    if (contextP->url == NULL)
      return NULL;
  }

  //
  // Pass 1: Build nameHT from object members
  //
  CorNode* memberP = objectNode->value.head;

  while (memberP != NULL)
  {
    if (memberP->name == NULL)
    {
      memberP = memberP->next;
      continue;
    }

    //
    // @import (JSON-LD 1.1 § 4.1.10) - load another context and apply this object's terms on top of
    // it. Not implemented, and not silently ignored either: it became a term named "@import" before,
    // and the client's imported terms simply never applied. NGSI-LD does not mention it (spec-doubts-2
    // #137) - 501 until it does.
    //
    if (strcmp(memberP->name, "@import") == 0)
    {
      CorLdErrorFunction errorFn = corLdErrorGet();

      if (errorFn != NULL)
        errorFn(501, "Not Implemented", "@import in an @context is not supported");

      return NULL;
    }

    //
    // @vocab - store the value; null (JSON-LD 1.1 § 9.15) leaves it unset
    //
    if (strcmp(memberP->name, "@vocab") == 0)
    {
      if (memberP->type == CorString)
      {
        contextP->vocab = corAllocStrdup(kaP, memberP->value.s);

        if (contextP->vocab == NULL)
          return NULL;
      }
      else if (memberP->type != CorNull)
        return invalid(memberP->name, "@vocab must be an IRI, a term, a compact IRI or null");

      memberP = memberP->next;
      continue;
    }

    //
    // Every other keyword (@base, @language, @direction, @propagate, @type, @version, @protected) is a
    // setting of the context, not a term - and nothing coraine uses: skipped, null or not. A name that only
    // looks like a keyword is not a term either (JSON-LD 1.1 API § 4.2.2, step 5: ignored).
    //
    if (memberP->name[0] == '@')
    {
      memberP = memberP->next;
      continue;
    }

    //
    // A term definition is a string, null, or an expanded term definition (an object) - § 9.15.
    // Anything else is an invalid term definition.
    //
    if ((memberP->type != CorString) && (memberP->type != CorNull) && (memberP->type != CorObject))
      return invalid(memberP->name, "a term definition must be an IRI, a compact IRI, a term, null or an object");

    //
    // A prefix of the core context (ngsi-ld, geojson) keeps its IRI: the core @context has absolute precedence (TS 104-175
    // § 8.2.4). The core's other terms need no such care: every lookup of a term asks the core first.
    //
    if (corePrefixIs(memberP->name) == true)
    {
      memberP = memberP->next;
      continue;
    }

    //
    // A name that is in the object twice: the last definition is the term's
    //
    CorLdItem* itemP = (CorLdItem*) corHashItemLookup(contextP->nameHT, memberP->name);
    bool       isNew = (itemP == NULL);

    if (isNew == true)
    {
      itemP = (CorLdItem*) corAlloc(kaP, sizeof(CorLdItem));

      if (itemP == NULL)
        return NULL;

      itemP->name = corAllocStrdup(kaP, memberP->name);

      if (itemP->name == NULL)
        return NULL;
    }

    itemP->id        = NULL;
    itemP->type      = NULL;
    itemP->container = CorLdContainerNone;
    itemP->flags     = 0;
    itemP->termId    = 0;

    const char* id = NULL;                       // stays NULL: the term is decoupled from any IRI

    if (memberP->type == CorString)
    {
      //
      // Simple mapping: "temperature": "https://..."
      //
      id = memberP->value.s;
    }
    else if (memberP->type == CorNull)
    {
      //
      // "temperature": null - the term decoupled from any IRI (JSON-LD 1.1 API § 4.2.2: a null value is
      // { "@id": null }). It stays in the context with id NULL: found by a lookup, so it neither falls back
      // on @vocab nor keeps an earlier context's definition, and expanded to nothing (corLdExpand).
      //
    }
    else
    {
      //
      // A scoped context - a term definition with an @context of its own - is not allowed in a user
      // @context (TS 104-175 § 8.2: it "could be used to modify terms defined in the core @context"),
      // and the answer is BadRequestData. The core context itself has one (ngsildproof), so the core
      // is exempt - it is the context the rule protects.
      //
      if ((corTreeLookup(memberP, "@context") != NULL) && ((url == NULL) || (corLdIsCoreContextUrl(url) == false)))
      {
        CorLdErrorFunction errorFn = corLdErrorGet();

        if (errorFn != NULL)
        {
          char detail[512];
          snprintf(detail, sizeof(detail), "term '%s' defines a scoped @context - not allowed in a user @context (TS 104-175 § 8.2)", memberP->name);
          errorFn(400, "Scoped Context Not Allowed", detail);
        }

        return NULL;
      }

      //
      // Object mapping: "temperature": { "@id": "...", "@type": "..." }
      //
      CorNode* idNodeP       = corTreeLookup(memberP, "@id");
      CorNode* typeNodeP     = corTreeLookup(memberP, "@type");
      CorNode* containerNodeP = corTreeLookup(memberP, "@container");

      if ((idNodeP != NULL) && (idNodeP->type == CorString))
        id = idNodeP->value.s;
      else if (idNodeP == NULL)
        id = itemP->name;
      else if (idNodeP->type != CorNull)                  // null: decoupled, as "term": null
        return invalid(memberP->name, "@id must be an IRI, a compact IRI, a term, a keyword or null");

      if ((typeNodeP != NULL) && (typeNodeP->type == CorString))
      {
        itemP->type = corAllocStrdup(kaP, typeNodeP->value.s);

        if (itemP->type == NULL)
          return NULL;
      }
      else if ((typeNodeP != NULL) && (typeNodeP->type != CorNull))  // null: no type coercion
        return invalid(memberP->name, "@type must be an IRI, a compact IRI, a term, a keyword or null");

      // Parse @container into the enum once here — checked on every term
      // lookup during expand/compact, so strcmp would be wasteful.
      // NGSI-LD ignores @graph if present (no graph semantics).
      if (containerNodeP != NULL && containerNodeP->type == CorString)
      {
        const char* c = containerNodeP->value.s;
        if      (strcmp(c, "@language") == 0)  itemP->container = CorLdContainerLanguage;
        else if (strcmp(c, "@index")    == 0)  itemP->container = CorLdContainerIndex;
        else if (strcmp(c, "@list")     == 0)  itemP->container = CorLdContainerList;
        else if (strcmp(c, "@set")      == 0)  itemP->container = CorLdContainerSet;
        else if (strcmp(c, "@type")     == 0)  itemP->container = CorLdContainerType;
        else if (strcmp(c, "@id")       == 0)  itemP->container = CorLdContainerId;
        else if (strcmp(c, "@graph")    == 0)  itemP->container = CorLdContainerGraph;
        else                                   itemP->container = CorLdContainerOther;
      }
    }

    //
    // An IRI that looks like a keyword and is none is no definition (JSON-LD 1.1 API § 4.2.2, step 14.2.2): the term is like
    // one the @context does not mention
    //
    if ((id != NULL) && (id[0] == '@') && (corLdKeywordIs(id) == false))
    {
      id               = itemP->name;
      itemP->type      = NULL;
      itemP->container = CorLdContainerNone;
    }

    if (id != NULL)
    {
      itemP->id = (id == itemP->name) ? itemP->name : corAllocStrdup(kaP, id);

      if (itemP->id == NULL)
        return NULL;
    }

    if ((isNew == true) && (corHashItemAdd(contextP->nameHT, itemP->name, itemP) != 0))
      return NULL;

    memberP = memberP->next;
  }

  //
  // Pass 2: Expand the id values, build valueHT
  //
  // A term that the core context defines is not in valueHT: its name means the core's IRI (core terms are looked up first),
  // so the IRI this context gives it must not be compacted to that name - it would not expand back.
  //
  CorLdContext* coreP = corLdCoreContext();

  for (int slot = 0; slot < contextP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* listItemP = contextP->nameHT->array[slot]; listItemP != NULL; listItemP = listItemP->next)
    {
      CorLdItem* itemP  = (CorLdItem*) listItemP->data;
      IdStatus   status = itemIdExpand(contextP, activeP, itemP, kaP, 0);

      if (status == IdCyclic)
        return invalid(itemP->name, "the definition refers to itself");
      else if (status == IdNull)
        return invalid(itemP->name, "its IRI is that of a term defined as null");
      else if (status == IdNoMemory)
        return NULL;

      if ((itemP->id == NULL) || (contextItemLookup(coreP, itemP->name) != NULL))
        continue;

      if (corHashItemAdd(contextP->valueHT, itemP->id, itemP) != 0)
        return NULL;
    }
  }

  return contextP;
}



// -----------------------------------------------------------------------------
//
// corLdContextFromObject -
//
CorLdContext* corLdContextFromObject(CorNode* objectNode, CorAlloc* kaP, const char* url)
{
  return contextFromObject(objectNode, kaP, url, NULL);
}



// -----------------------------------------------------------------------------
//
// contextFromTree - corLdContextFromTree, with the contexts before this one, and the number of downloads around it
//
static CorLdContext* contextFromTree(CorNode* contextNode, CorAlloc* kaP, const char* baseUrl, ActiveContext* activeP, int depth)
{
  if (contextNode->type == CorString)
  {
    //
    // IRI reference - resolve it against the URL of the @context it appeared in, then download
    // and parse. 'baseUrl' is NULL for an @context that arrived inline in a request body, and
    // corLdUrlResolve then leaves the reference exactly as it is.
    //
    return corLdContextFromUrlAt(corLdUrlResolve(baseUrl, contextNode->value.s, kaP), kaP, depth);
  }

  if (contextNode->type == CorObject)
  {
    //
    // Inline context object
    //
    return contextFromObject(contextNode, kaP, NULL, activeP);
  }

  if (contextNode->type == CorArray)
  {
    //
    // Array of contexts
    //
    int count = 0;

    for (CorNode* childP = contextNode->value.head; childP != NULL; childP = childP->next)
      count += 1;

    CorLdContext* contextP = (CorLdContext*) corAlloc(kaP, sizeof(CorLdContext));

    if (contextP == NULL)
      return NULL;

    memset(contextP, 0, sizeof(CorLdContext));
    contextP->isArray  = true;
    contextP->contextV = (CorLdContext**) corAlloc(kaP, count * sizeof(CorLdContext*));

    if (contextP->contextV == NULL)
      return NULL;

    ActiveContext active = { contextP, activeP };

    for (CorNode* childP = contextNode->value.head; childP != NULL; childP = childP->next)
    {
      //
      // null clears the active context (JSON-LD 1.1 § 4.1.9): the contexts before it no longer apply
      //
      if (childP->type == CorNull)
      {
        contextP->contexts = 0;
        active.outerP      = NULL;
        continue;
      }

      CorLdContext* elementP = contextFromTree(childP, kaP, baseUrl, &active, depth);

      //
      // An element that cannot be resolved fails the whole @context. Carrying on without it
      // would leave the terms it defines to fall back on the default context, and the request
      // would be accepted with the Entity stored under the wrong Attribute names.
      // TS 104-176 clause 6: LdContextNotAvailable, 504 - raised by the caller.
      //
      if (elementP == NULL)
        return NULL;

      contextP->contextV[contextP->contexts] = elementP;
      contextP->contexts += 1;
    }

    return contextP;
  }

  //
  // "@context": null - no user context: an empty one, so the caller does not take it for one that cannot
  // be resolved
  //
  if (contextNode->type == CorNull)
  {
    CorNode empty;

    memset(&empty, 0, sizeof(empty));
    empty.type = CorObject;

    return contextFromObject(&empty, kaP, NULL, NULL);
  }

  //
  // Anything else is no @context (JSON-LD 1.1 API § 4.1.2, step 5.3: 'invalid local context')
  //
  return invalid("@context", "an @context must be an IRI, an object, an array of these, or null");
}



// -----------------------------------------------------------------------------
//
// corLdContextFromTreeAt - internal, for corLdDownload.c: corLdContextFromTree, 'depth' downloads down
//
CorLdContext* corLdContextFromTreeAt(CorNode* contextNode, CorAlloc* kaP, const char* baseUrl, int depth)
{
  return contextFromTree(contextNode, kaP, baseUrl, NULL, depth);
}



// -----------------------------------------------------------------------------
//
// corLdContextFromTree -
//
CorLdContext* corLdContextFromTree(CorNode* contextNode, CorAlloc* kaP, const char* baseUrl)
{
  if (contextNode == NULL)
    return NULL;

  return contextFromTree(contextNode, kaP, baseUrl, NULL, 0);
}
