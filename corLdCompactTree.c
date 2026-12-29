//
// FILE            corLdCompactTree.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <string.h>                                  // strcmp, strlen, memcpy, memmove

#include "corTree/CorNode.h"                         // CorNode, CorObject, CorArray
#include "corJsonld/CorLdItem.h"                       // CorLdItem, CorLdContainer*
#include "corJsonld/CorLdContext.h"                     // CorLdContext
#include "corJsonld/corLdTraceLevels.h"                // CorLdTCompact
#include "corJsonld/corLdInit.h"                       // corLdCoreContext
#include "corJsonld/corLdCompact.h"                    // corLdCompact
#include "corJsonld/corLdExpand.h"                      // contextItemLookup
#include "corJsonld/corLdCompactTree.h"                // Own interface



// -----------------------------------------------------------------------------
//
// compactObject - recursively compact all names inside an object
//
// -----------------------------------------------------------------------------
//
// vocabValueCompact - compact one value of an @type:@vocab term
//
// The mirror of vocabValueExpand: the part before a registrant-declared suffix
// is compacted and the suffix follows it. Done IN PLACE - the compacted term is
// never longer than its IRI, so the suffix only ever moves towards the front of
// the value's own buffer. Should a compaction ever come out longer, the value
// is left as it was.
//
static void vocabValueCompact(CorLdContext* coreP, CorLdItem* termItemP, CorNode* valueP, CorAlloc* kaP)
{
  CorLdVocabValueSuffix suffixFn = corLdGetVocabValueSuffix();
  int                   ix       = (suffixFn != NULL) ? suffixFn(termItemP->name, valueP->value.s) : -1;

  if (ix <= 0)
  {
    const char* cv = corLdCompact(coreP, valueP->value.s, kaP);
    if (cv != NULL) valueP->value.s = (char*) cv;
    return;
  }

  char* valueS = valueP->value.s;
  char  saved  = valueS[ix];

  //
  // The compacted term may point INTO the value itself (the tail of the IRI),
  // so it is measured while the term is still terminated, and moved to the front
  // before the suffix is put back and moved up behind it. Both moves go towards
  // the front and stay within [0, ix) and [ix, end) respectively.
  //
  valueS[ix] = 0;

  const char* cv    = corLdCompact(coreP, valueS, kaP);
  int         cvLen = (cv != NULL) ? (int) strlen(cv) : -1;

  if ((cv == NULL) || (cvLen > ix))
  {
    valueS[ix] = saved;
    return;
  }

  memmove(valueS, cv, cvLen);
  valueS[ix] = saved;
  memmove(&valueS[cvLen], &valueS[ix], strlen(&valueS[ix]) + 1);
}



static void compactArray(CorNode* arrayP, CorLdContext* coreP, int level, CorAlloc* kaP);

static void compactObject(CorNode* objectP, CorLdContext* coreP, int level, CorAlloc* kaP)
{
  if (objectP == NULL || objectP->type != CorObject)
    return;

  for (CorNode* childP = objectP->value.head; childP != NULL; childP = childP->next)
  {
    if (childP->name == NULL)
      continue;

    //
    // Skip @-prefixed names - JSON-LD directives, not data
    //
    if (childP->name[0] == '@')
      continue;

    //
    // Compact the name
    //
    const char* compacted = corLdCompact(coreP, childP->name, kaP);

    if (compacted != NULL)
      childP->name = (char*) compacted;

    // @container: "@language" / "@index" — value's keys are opaque (BCP-47
    // language tags or user-defined index strings). Never reverse-map them.
    //
    // Look up in the request context first (the ETSI test-suite context
    // and other user contexts may override or define terms). Fall back
    // to core, which carries the canonical NGSI-LD term metadata
    // (@type, @container) that user contexts inherit by reference.
    // (Without a user context, coreP IS the core: not looked up twice.)
    CorLdItem* termItemP = contextItemLookup(coreP, childP->name);
    if ((termItemP == NULL) && (coreP != corLdCoreContext()))
      termItemP = contextItemLookup(corLdCoreContext(), childP->name);
    //
    // ... and a JsonProperty's `json`, where the spec is blunt: "Raw
    // unexpandable JSON which shall not be interpreted as JSON-LD using the
    // supplied @context" (TS 104-175, clause 5). We were interpreting it - a
    // key under the core @vocab came back stripped:
    //
    //   in : "json": { "https://uri.etsi.org/ngsi-ld/default-context/foo": 1 }
    //   out: "json": { "foo": 1 }
    //
    // The same for every term the context types @json: the expansion leaves its value as it is, so there is nothing
    // to compact in it.
    //
    // ⚠️ NOT extended to VK_VALUE, although corLdExpandTree lists it and the
    // symmetry is tempting. A Property's value reaches expansion in two shapes
    // and only one of them is recognisable there: in NORMALIZED input the
    // `value` key is present and the expander leaves the subtree alone, but in
    // SIMPLIFIED input the attribute IS the value, nothing yet marks it as one,
    // and its keys get @vocab-expanded like any other term. Compaction has to
    // undo that, so making `value` opaque here broke simplified round-tripping
    // (create_entity_simplified: `num` came back as
    // `.../default-context/num`).
    //
    // Which leaves a real ambiguity rather than a bug: on the way out, a key
    // that IS literally a default-context IRI is indistinguishable from a short
    // key that was expanded on the way in. It cannot be preserved without
    // knowing which it was, and the wire format does not say. Recorded as C4 in
    // coraine/doc/tutorial-doubts.md; `json` is the half the spec settles.
    //
    int  vk         = (termItemP != NULL) ? KJF_VK_ID(termItemP->flags) : KJF_VK_NONE;
    bool opaqueKeys = (termItemP != NULL &&
                       ((termItemP->container & CORLD_CONTAINER_OPAQUE_KEYS) != 0 ||
                        vk == KJF_VK_JSON ||
                        ((termItemP->type != NULL) && (strcmp(termItemP->type, "@json") == 0))));

    //
    // For "type" fields at entity level, also compact the string value (e.g. full URI -> "Vehicle")
    // At attribute level (level 1+), "type" values are NGSI-LD keywords, not expanded URIs.
    //
    if (strcmp(childP->name, "type") == 0)
    {
      if (childP->type == CorString)
      {
        const char* compactedValue = corLdCompact(coreP, childP->value.s, kaP);

        if (compactedValue != NULL)
          childP->value.s = (char*) compactedValue;
      }
      else if (childP->type == CorArray)
      {
        for (CorNode* elemP = childP->value.head; elemP != NULL; elemP = elemP->next)
        {
          if (elemP->type == CorString)
          {
            const char* compactedValue = corLdCompact(coreP, elemP->value.s, kaP);

            if (compactedValue != NULL)
              elemP->value.s = (char*) compactedValue;
          }
        }
      }
    }
    //
    // Mirror of the expansion-side @type:@vocab handling: terms whose
    // values were vocab-expanded must be vocab-compacted on the way out
    // so the wire shape uses the response @context's short forms.
    // Examples: propertyNames, relationshipNames, watchedAttributes,
    // attributeList, typeNames, objectType, vocab.
    //
    else if (termItemP != NULL &&
             termItemP->type != NULL &&
             strcmp(termItemP->type, "@vocab") == 0)
    {
      if (childP->type == CorString)
        vocabValueCompact(coreP, termItemP, childP, kaP);
      else if (childP->type == CorArray)
      {
        for (CorNode* elemP = childP->value.head; elemP != NULL; elemP = elemP->next)
        {
          if (elemP->type == CorString)
            vocabValueCompact(coreP, termItemP, elemP, kaP);
        }
      }
    }

    //
    // Recurse into sub-objects and arrays of objects.
    // Skip recursion when the term's container marks the inner keys as
    // opaque (see @container handling above).
    //
    //
    // An @index map (a simplified multi-attribute's "dataset", keyed by datasetId):
    // its KEYS are index strings and stay as they are, but each VALUE is an ordinary
    // node whose members are compacted like any other.
    //
    if ((termItemP != NULL) && ((termItemP->container & CorLdContainerIndex) != 0) && (childP->type == CorObject))
    {
      for (CorNode* indexedP = childP->value.head; indexedP != NULL; indexedP = indexedP->next)
      {
        if (indexedP->type == CorObject)
          compactObject(indexedP, coreP, level + 1, kaP);
      }
      continue;
    }

    if (opaqueKeys)
      continue;

    if (childP->type == CorObject)
      compactObject(childP, coreP, level + 1, kaP);
    else if (childP->type == CorArray)
      compactArray(childP, coreP, level + 1, kaP);
  }
}



// -----------------------------------------------------------------------------
//
// compactArray - compact the objects in an array, at any depth
//
// Arrays nest: a temporal "languageMaps" is [[{"languageMap": {...}}, time], ...],
// and an object two arrays down is as much a node as one directly inside.
//
static void compactArray(CorNode* arrayP, CorLdContext* coreP, int level, CorAlloc* kaP)
{
  for (CorNode* itemP = arrayP->value.head; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->type == CorObject)
      compactObject(itemP, coreP, level, kaP);
    else if (itemP->type == CorArray)
      compactArray(itemP, coreP, level, kaP);
  }
}



// -----------------------------------------------------------------------------
//
// corLdCompactTreeWith -
//
void corLdCompactTreeWith(CorNode* treeP, CorLdContext* ctxP, CorAlloc* kaP)
{
  if (treeP == NULL || ctxP == NULL)
    return;

  if (treeP->type == CorObject)
  {
    compactObject(treeP, ctxP, 0, kaP);
  }
  else if (treeP->type == CorArray)
  {
    for (CorNode* itemP = treeP->value.head; itemP != NULL; itemP = itemP->next)
      compactObject(itemP, ctxP, 0, kaP);
  }
}



// -----------------------------------------------------------------------------
//
// corLdCompactTree -
//
void corLdCompactTree(CorNode* treeP, CorAlloc* kaP)
{
  corLdCompactTreeWith(treeP, corLdCoreContext(), kaP);
}
