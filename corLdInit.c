//
// FILE            corLdInit.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <unistd.h>                              // usleep
#include <stdbool.h>                                 // bool, true, false
#include <stdlib.h>                                  // malloc, free
#include <string.h>                                  // memset, memcpy, strcmp

#include <pthread.h>                                 // pthread_mutex_init, pthread_mutex_destroy

#include "corBase/corMemory.h"                        // corMalloc
#include "corLog/corLog.h"                            // COR_E
#include "corTree/CorNode.h"                         // CorNode
#include "corJson/corJsonParse.h"                    // corJsonParse
#include "corTree/corTreeLookup.h"                   // corTreeLookup
#include "corJson/corJsonCreate.h"                   // corJsonCreate
#include "corAlloc/corAlloc.h"                        // corAlloc
#include "corAlloc/corAllocStrdup.h"                 // corAllocStrdup
#include "corAlloc/CorAlloc.h"                        // CorAlloc
#include "corHash/corHash.h"                         // CorHashTable, CorHashListItem, corHashItemAdd, corHashItemLookup
#include "corJsonld/corLdTraceLevels.h"                // CorLdTInit
#include "corJsonld/CorLdItem.h"                       // CorLdItem
#include "corJsonld/CorLdContext.h"                    // CorLdContext
#include "corJsonld/corLdContextParse.h"               // corLdContextFromObject
#include "corJsonld/corLdExpand.h"                     // contextVocab
#include "corJsonld/CorLdContextCache.h"               // CorLdContextCache
#include "corJsonld/corLdCache.h"                      // corLdCacheInsert
#include "corJsonld/corLdDownload.h"                   // corLdContextFromUrl
#include "corJsonld/corLdCoreContextBody.h"            // corLdCoreContextBody
#include "corJsonld/corLdInit.h"                       // Own interface



// -----------------------------------------------------------------------------
//
// Global state
//
static CorLdContextCache      corLdGlobalCache;
static CorLdContext*          corLdCoreContextP     = NULL;
static const char*            corLdCoreUrl          = CORLD_CORE_CONTEXT_URL;
static bool                  corLdInitialized      = false;

// Core @vocab — the core context ALWAYS carries @vocab (corLdInit refuses
// to start without one); cached here with its length so the expand hot
// path uses it directly, no per-call context walk.
const char* corLdCoreVocab    = NULL;
int         corLdCoreVocabLen = 0;

// -----------------------------------------------------------------------------
//
// Core-context prefix snapshot — { name, id } pairs captured pre-rewrite
//
// coreContextRewriteToShort flattens every core term's id to its short
// name (for the hot expand/compact path). That destroys the only place
// the broker can read prefix-shaped IRIs like `ngsi-ld → https://uri.etsi.org/ngsi-ld/`,
// which compact-IRI emission needs (e.g. to render
// `ngsi-ld:default-context/almostFull` when @vocab strip would be
// ambiguous). We grab the snapshot pre-rewrite once at init and serve
// it via corLdCorePrefixes() for prefixCompact's longest-match scan.
//
// CorLdCorePrefix: in corLdInit.h - defined once (C17 rejects a second definition of the struct in this
// translation unit; C23, gcc 15's default, accepts an identical one - so it built where gcc was new)

static CorLdCorePrefix  corePrefixV[16];   // tiny set in practice (NGSI-LD core has 2: ngsi-ld + geojson)
static int             corePrefixN = 0;

// Public accessor (declared in corLdInit.h).
const CorLdCorePrefix* corLdCorePrefixes(int* countP)
{
  if (countP != NULL) *countP = corePrefixN;
  return corePrefixV;
}

// Snapshot prefix-shaped core terms before the rewrite. Prefix shape: id
// ends with '/', '#', or ':'. Recurses for isArray, dedup by name.
static void coreContextPrefixSnapshot(CorLdContext* contextP)
{
  if (contextP == NULL || contextP->ignored == true)
    return;

  if (contextP->isArray == true)
  {
    for (int ix = 0; ix < contextP->contexts; ix++)
      coreContextPrefixSnapshot(contextP->contextV[ix]);
    return;
  }

  for (int slot = 0; slot < contextP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* lP = contextP->nameHT->array[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itP = (CorLdItem*) lP->data;
      if (itP->id == NULL) continue;

      int idLen = (int) strlen(itP->id);
      if (idLen < 1) continue;
      char last = itP->id[idLen - 1];
      if (last != '/' && last != '#' && last != ':') continue;

      // Dedup by name (compound contexts can re-introduce the same prefix)
      bool dup = false;
      for (int i = 0; i < corePrefixN; i++)
        if (strcmp(corePrefixV[i].name, itP->name) == 0) { dup = true; break; }
      if (dup) continue;

      if (corePrefixN >= (int)(sizeof(corePrefixV)/sizeof(corePrefixV[0]))) return;
      corePrefixV[corePrefixN].name  = itP->name;
      corePrefixV[corePrefixN].id    = itP->id;
      corePrefixV[corePrefixN].idLen = idLen;
      corePrefixN++;
    }
  }
}


// -----------------------------------------------------------------------------
//
// The PRISTINE core context — a copy, never rewritten
//
// coreContextRewriteToShort() sets every core term's id to its own name, so the
// working core context knows NONE of its own IRIs. That is a good optimisation
// for the hot expand path; whatever needs a real core IRI asks this copy:
//
//   - the reverse lookups (corLdCompact, corLdCoreItemByIri): valueCompare()
//     dereferences itemP->id at LOOKUP time, so the working copy's valueHT
//     compares an IRI against a short name and never matches
//   - corLdPrefixExpand(): the IRI of a core prefix
//   - the prefix snapshot (corLdCorePrefixes)
//
// Costs a copy of ~200 terms at init and nothing per request.
//
static CorLdContext* corLdCorePristineP = NULL;



// -----------------------------------------------------------------------------
//
// corLdCorePristine -
//
CorLdContext* corLdCorePristine(void)
{
  return corLdCorePristineP;
}



// -----------------------------------------------------------------------------
//
// coreContextCopy - a copy of a context's terms: tables and items of its own, the strings shared
//
// The items' KJF_* flags are copied too: the pristine items are handed OUT - corLdExpand returns one as *itemPP and
// corLdExpandTree then ORs itemP->flags onto the node, which is how a structural member is told from a sub-attribute.
//
static CorLdContext* coreContextCopy(CorLdContext* contextP, CorAlloc* kaP)
{
  CorLdContext* copyP = (CorLdContext*) corAlloc(kaP, sizeof(CorLdContext));

  if (copyP == NULL)
    return NULL;

  *copyP      = *contextP;
  copyP->next = NULL;

  if (contextP->isArray == true)
  {
    copyP->contextV = (CorLdContext**) corAlloc(kaP, contextP->contexts * sizeof(CorLdContext*));

    if (copyP->contextV == NULL)
      return NULL;

    for (int ix = 0; ix < contextP->contexts; ix++)
    {
      copyP->contextV[ix] = coreContextCopy(contextP->contextV[ix], kaP);

      if (copyP->contextV[ix] == NULL)
        return NULL;
    }

    return copyP;
  }

  if (contextP->nameHT == NULL)                    // another version of the core: no terms (CorLdContext.ignored)
    return copyP;

  copyP->nameHT  = corHashTableCreate(kaP, contextP->nameHT->hashCodeFunction,  contextP->nameHT->compareFunction,  contextP->nameHT->arraySize);
  copyP->valueHT = corHashTableCreate(kaP, contextP->valueHT->hashCodeFunction, contextP->valueHT->compareFunction, contextP->valueHT->arraySize);

  if ((copyP->nameHT == NULL) || (copyP->valueHT == NULL))
    return NULL;

  for (int slot = 0; slot < contextP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* lP = contextP->nameHT->array[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itemP = (CorLdItem*) corAlloc(kaP, sizeof(CorLdItem));

      if (itemP == NULL)
        return NULL;

      *itemP = *((CorLdItem*) lP->data);

      if (corHashItemAdd(copyP->nameHT, itemP->name, itemP) != 0)
        return NULL;

      if ((itemP->id != NULL) && (corHashItemAdd(copyP->valueHT, itemP->id, itemP) != 0))
        return NULL;
    }
  }

  return copyP;
}



// -----------------------------------------------------------------------------
//
// corLdCoreItemByIri - the core term a fully-expanded IRI names, or NULL
//
// A plain reverse lookup in the pristine copy, where valueHT's keys and
// itemP->id agree because nothing flattened them.
//
static struct CorLdItem* pristineReverseLookup(CorLdContext* contextP, const char* iri)
{
  if (contextP == NULL || contextP->ignored == true)
    return NULL;

  if (contextP->isArray == true)
  {
    for (int ix = contextP->contexts - 1; ix >= 0; ix--)
    {
      struct CorLdItem* itemP = pristineReverseLookup(contextP->contextV[ix], iri);

      if (itemP != NULL)
        return itemP;
    }

    return NULL;
  }

  return (struct CorLdItem*) corHashItemLookup(contextP->valueHT, iri);
}


struct CorLdItem* corLdCoreItemByIri(const char* iri)
{
  if (iri == NULL)
    return NULL;

  return pristineReverseLookup(corLdCorePristineP, iri);
}


static CorLdDownloadFunction  corLdDownloadFn       = NULL;
static CorLdErrorFunction     corLdErrorFn          = NULL;



// -----------------------------------------------------------------------------
//
// corLdCoreContext -
//
CorLdContext* corLdCoreContext(void)
{
  return corLdCoreContextP;
}



// -----------------------------------------------------------------------------
//
// corLdCacheGet - internal, used by corLdCache.c via extern
//
CorLdContextCache* corLdCacheGet(void)
{
  return &corLdGlobalCache;
}



// -----------------------------------------------------------------------------
//
// corLdConcurrencySet / corLdOwner / corLdSleepMs - see corLdInit.h
//
static CorLdOwnerFunction corLdOwnerFn = NULL;
static CorLdSleepFunction corLdSleepFn = NULL;

void corLdConcurrencySet(CorLdOwnerFunction ownerFn, CorLdSleepFunction sleepFn)
{
  corLdOwnerFn = ownerFn;
  corLdSleepFn = sleepFn;
}

uintptr_t corLdOwner(void)
{
  return (corLdOwnerFn != NULL) ? corLdOwnerFn() : (uintptr_t) pthread_self();
}

void corLdSleepMs(int ms)
{
  if (corLdSleepFn != NULL)
    corLdSleepFn(ms);
  else
    usleep(ms * 1000);
}



// -----------------------------------------------------------------------------
//
// corLdDownloadGet - internal, used by corLdDownload.c via extern
//
CorLdDownloadFunction corLdDownloadGet(void)
{
  return corLdDownloadFn;
}



// -----------------------------------------------------------------------------
//
// corLdErrorGet - internal, used by corLdDownload.c via extern
//
CorLdErrorFunction corLdErrorGet(void)
{
  return corLdErrorFn;
}



// -----------------------------------------------------------------------------
//
// corLdCoreUrlGet - internal, used by corLdDownload.c via extern: the URL of the core context, configured or default
//
const char* corLdCoreUrlGet(void)
{
  return corLdCoreUrl;
}



// -----------------------------------------------------------------------------
//
// coreContextRewriteToShort - rewrite each core item's id to its name
//
// The core-context shortcut keeps NGSI-LD core terms in their short form
// throughout the broker pipeline (parse, cache, DB, render). Done here at
// init time, exactly once: corLdExpand naturally returns the short name for
// any core term thereafter, with no per-call branching.
//
// Items whose id is a JSON-LD keyword (e.g. "id" -> "@id", "type" -> "@type")
// must keep their id intact so the @-keyword bypass in expandObject and the
// @type-value branch continue to fire.
//
static void coreContextRewriteToShort(CorLdContext* contextP)
{
  if (contextP->isArray == true)
  {
    for (int ix = 0; ix < contextP->contexts; ix++)
      coreContextRewriteToShort(contextP->contextV[ix]);
    return;
  }

  if (contextP->nameHT == NULL)
    return;

  for (int slot = 0; slot < contextP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* lP = contextP->nameHT->array[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itemP = (CorLdItem*) lP->data;

      if ((itemP->id == NULL) || (itemP->id[0] == '@'))
        continue;

      itemP->id = itemP->name;
    }
  }
}



// -----------------------------------------------------------------------------
//
// coreTermFlags - the KJF_* bits for a core-context term, by short name
//
// Classified once (at core-context load) and copied onto every CorNode whose
// term resolves to this item — so the broker tells structural members from
// sub-attributes (and which value-key) with a bit test, never a strcmp chain.
//
static unsigned char coreTermFlags(const char* name)
{
  unsigned char flags = KJF_CORE_TERM;   // every core-context term

  unsigned char vk = KJF_VK_NONE;
  if      (strcmp(name, "value")       == 0)  vk = KJF_VK_VALUE;
  else if (strcmp(name, "object")      == 0)  vk = KJF_VK_OBJECT;
  else if (strcmp(name, "languageMap") == 0)  vk = KJF_VK_LANGUAGEMAP;
  else if (strcmp(name, "vocab")       == 0)  vk = KJF_VK_VOCAB;
  else if (strcmp(name, "valueList")   == 0)  vk = KJF_VK_VALUELIST;
  else if (strcmp(name, "objectList")  == 0)  vk = KJF_VK_OBJECTLIST;
  else if (strcmp(name, "json")        == 0)  vk = KJF_VK_JSON;

  if (vk != KJF_VK_NONE)
    flags |= KJF_ATTR_TERM | (vk << KJF_VK_SHIFT);

  // Structural attribute members that are not value-keys. valueType and
  // objectType are @vocab-coerced (their value is a type term, not a
  // sub-Property) — without KJF_ATTR_TERM they would be wrongly reified as
  // a { "type":"Property", "value":... } sub-attribute on input-normalize.
  // (Classification runs once at core-context load, not per request.)
  if ((strcmp(name, "type")       == 0) ||
      (strcmp(name, "observedAt") == 0) ||
      (strcmp(name, "expiresAt")  == 0) ||
      (strcmp(name, "unitCode")   == 0) ||
      (strcmp(name, "datasetId")  == 0) ||
      (strcmp(name, "valueType")  == 0) ||
      (strcmp(name, "objectType") == 0))
    flags |= KJF_ATTR_TERM;

  // A user-defined TemporalProperty's value keys (corNgsild's ldTemporalTermsAdd adds them at startup): its
  // value, never a sub-attribute
  if ((strcmp(name, "dateTimeValue") == 0) || (strcmp(name, "dateValue") == 0) || (strcmp(name, "timeValue") == 0))
    flags |= KJF_ATTR_TERM;

  return flags;
}



// -----------------------------------------------------------------------------
//
// coreContextClassifyFlags - set CorLdItem.flags on every core-context item
//
static void coreContextClassifyFlags(CorLdContext* contextP)
{
  if (contextP->isArray == true)
  {
    for (int ix = 0; ix < contextP->contexts; ix++)
      coreContextClassifyFlags(contextP->contextV[ix]);
    return;
  }

  if (contextP->nameHT == NULL)
    return;

  for (int slot = 0; slot < contextP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* lP = contextP->nameHT->array[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itemP = (CorLdItem*) lP->data;

      itemP->flags = coreTermFlags(itemP->name);
    }
  }
}



// -----------------------------------------------------------------------------
//
// coreNameTable - the context of the core that holds the terms (the core is one object context)
//
static CorLdContext* coreNameTable(CorLdContext* contextP)
{
  while ((contextP != NULL) && (contextP->isArray == true))
    contextP = (contextP->contexts > 0) ? contextP->contextV[0] : NULL;

  return ((contextP != NULL) && (contextP->nameHT != NULL)) ? contextP : NULL;
}



// -----------------------------------------------------------------------------
//
// corLdCoreTermsAdd -
//
int corLdCoreTermsAdd(const CorLdCoreTerm* termV, CorAlloc* kaP)
{
  CorLdContext* coreP = coreNameTable(corLdCoreContextP);

  if (coreP == NULL)
    return -1;

  int added = 0;

  for (const CorLdCoreTerm* tP = termV; (tP != NULL) && (tP->name != NULL); tP++)
  {
    if (corHashItemLookup(coreP->nameHT, tP->name) != NULL)
      continue;   // the core has it already - its own definition stands

    CorLdItem* itemP = (CorLdItem*) corAlloc(kaP, sizeof(CorLdItem));

    if (itemP == NULL)
      return -1;

    memset(itemP, 0, sizeof(CorLdItem));

    //
    // Born in the form coreContextRewriteToShort gives every core term: id = name,
    // so it expands to itself and is stored, matched and rendered short.
    //
    itemP->name      = corAllocStrdup(kaP, tP->name);
    itemP->id        = itemP->name;
    itemP->type      = (tP->type != NULL) ? corAllocStrdup(kaP, tP->type) : NULL;
    itemP->container = CorLdContainerNone;

    if ((itemP->name == NULL) || ((tP->type != NULL) && (itemP->type == NULL)))
      return -1;

    itemP->flags     = coreTermFlags(itemP->name);

    if ((corHashItemAdd(coreP->nameHT, itemP->name, itemP) != 0) || (corHashItemAdd(coreP->valueHT, itemP->id, itemP) != 0))
      return -1;

    ++added;
  }

  return added;
}



// -----------------------------------------------------------------------------
//
// coreItemV - core items by termId (corLdCoreTermIdsSet fills it, corLdCoreItemById reads it)
//
static CorLdItem**  coreItemV     = NULL;
static int          coreItemCount = 0;



// -----------------------------------------------------------------------------
//
// corLdCoreTermIdsSet -
//
int corLdCoreTermIdsSet(const char* const* nameV, int count, CorAlloc* kaP, const char** missingP)
{
  CorLdContext* coreP     = coreNameTable(corLdCoreContextP);
  CorLdContext* pristineP = coreNameTable(corLdCorePristineP);

  if ((coreP == NULL) || (count < 1) || (count > 0x10000))
    return -1;

  CorLdItem** itemV = (CorLdItem**) corAlloc(kaP, count * sizeof(CorLdItem*));

  if (itemV == NULL)
    return -1;

  memset(itemV, 0, count * sizeof(CorLdItem*));

  for (int id = 1; id < count; id++)
  {
    CorLdItem* itemP = (CorLdItem*) corHashItemLookup(coreP->nameHT, nameV[id]);

    if (itemP == NULL)
      continue;   // not a term of this core context

    itemP->termId = (uint16_t) id;
    itemV[id]     = itemP;

    CorLdItem* twinP = (pristineP != NULL) ? (CorLdItem*) corHashItemLookup(pristineP->nameHT, nameV[id]) : NULL;

    if (twinP != NULL)
      twinP->termId = (uint16_t) id;
  }

  //
  // Every core term must have an id - the core context is fixed at startup, so a
  // term without one is a table that does not match the core, found here and not
  // by a request that took the "not a core term" path.
  //
  for (int slot = 0; slot < coreP->nameHT->arraySize; slot++)
  {
    for (CorHashListItem* lP = coreP->nameHT->array[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itemP = (CorLdItem*) lP->data;

      if (itemP->termId == 0)
      {
        if (missingP != NULL)
          *missingP = itemP->name;
        return -1;
      }
    }
  }

  coreItemV     = itemV;
  coreItemCount = count;

  return 0;
}



// -----------------------------------------------------------------------------
//
// corLdCoreItemById -
//
struct CorLdItem* corLdCoreItemById(uint16_t termId)
{
  if ((termId == 0) || (termId >= coreItemCount))
    return NULL;

  return coreItemV[termId];
}



// -----------------------------------------------------------------------------
//
// coreContextPrepare - what every core context gets, once: its terms classified, its pristine copy, the prefix snapshot, and
// its terms rewritten to their short names, so the expander returns those for core terms with zero per-call work
//
static bool coreContextPrepare(CorLdContext* contextP, CorAlloc* kaP)
{
  coreContextClassifyFlags(contextP);

  corLdCorePristineP = coreContextCopy(contextP, kaP);
  if (corLdCorePristineP == NULL)
    return false;

  coreContextPrefixSnapshot(corLdCorePristineP);
  coreContextRewriteToShort(contextP);

  return true;
}



// -----------------------------------------------------------------------------
//
// coreContextFromEmbedded - parse the compiled-in core context body
//
static CorLdContext* coreContextFromEmbedded(CorAlloc* kaP)
{
  //
  // A copy, because corJsonParse is destructive
  //
  char* body = (char*) corMalloc(sizeof(corLdCoreContextBody));

  if (body == NULL)
    return NULL;

  memcpy(body, corLdCoreContextBody, sizeof(corLdCoreContextBody));

  CorJson       corJson;
  CorJson*      corJsonP = corJsonCreate(&corJson, kaP);
  CorNode*      treeP    = corJsonParse(corJsonP, body);
  CorLdContext* contextP = (treeP != NULL) ? corLdContextFromObject(corTreeLookup(treeP, "@context"), kaP, CORLD_CORE_CONTEXT_URL) : NULL;

  if ((contextP != NULL) && (coreContextPrepare(contextP, kaP) == true))
  {
    //
    // Preserve the compiled-in body for GET /jsonldContexts/{id}.
    // corLdCoreContextBody lives for the process lifetime, so we point at
    // it directly rather than duplicating.
    //
    // Its kind is "Cached" (§ 13.1): a copy of the @context at an external URL, kept so that it is
    // never downloaded - compiled in instead of fetched. Not "ImplicitlyCreated", which is a @context
    // the broker creates ex-novo for a user request. As every Cached one, it is not served on demand
    // (§ 13.4.4: OperationNotSupported), its metadata is.
    //
    contextP->body = (char*) corLdCoreContextBody;
    contextP->kind = CorLdKindCached;
    corLdCacheInsert(contextP);
  }
  else
    contextP = NULL;

  free(body);
  return contextP;
}



// -----------------------------------------------------------------------------
//
// corLdInit -
//
int corLdInit(CorAlloc* kaP, const char* coreContextUrl, CorLdDownloadFunction downloadFn, CorLdErrorFunction errorFn)
{
  if (corLdInitialized == true)
    return 0;

  if (kaP == NULL)
    return -1;

  memset(&corLdGlobalCache, 0, sizeof(corLdGlobalCache));
  pthread_mutex_init(&corLdGlobalCache.mutex, NULL);
  corLdGlobalCache.maxEntries = 100;
  corLdGlobalCache.kaP        = kaP;
  corLdDownloadFn             = downloadFn;
  corLdErrorFn                = errorFn;
  corLdInitialized            = true;

  if (coreContextUrl != NULL)
  {
    corLdCoreUrl = corAllocStrdup(kaP, coreContextUrl);

    if (corLdCoreUrl == NULL)
    {
      corLdCleanup();
      return -1;
    }
  }

  //
  // If no URL given, or it matches the default, use the embedded body
  //
  if (strcmp(corLdCoreUrl, CORLD_CORE_CONTEXT_URL) == 0)
    corLdCoreContextP = coreContextFromEmbedded(kaP);
  else
  {
    //
    // Non-default URL: download from network
    //
    CorLdContext* contextP = corLdContextFromUrl(coreContextUrl, kaP);

    //
    // A document whose @context is one other - its URL, or an array of one: the core is that one
    //
    while ((contextP != NULL) && (contextP->isArray == true) && (contextP->contexts == 1))
      contextP = contextP->contextV[0];

    if ((contextP != NULL) && (coreContextPrepare(contextP, kaP) == true))
      corLdCoreContextP = contextP;
  }

  if (corLdCoreContextP == NULL)
  {
    corLdCleanup();
    return -1;
  }

  //
  // The core context MUST declare @vocab — it's the unconditional fallback
  // for any short term no context defined explicitly (JSON-LD § 4.1.2).
  // Without it, corLdExpand has no way to construct an IRI for unknown user
  // terms and would silently leak them downstream, corrupting cache / DB /
  // distop comparisons that all assume fully-expanded IRIs.
  //
  // Refuse to start rather than discover this on the Nth request after
  // some entity has already been persisted with bare names.
  //
  corLdCoreVocab = contextVocab(corLdCoreContextP);
  if (corLdCoreVocab == NULL)
  {
    COR_E("Core context has no @vocab member — broker cannot expand unknown user terms. Refusing to start.");
    corLdCleanup();
    return -1;
  }
  corLdCoreVocabLen = (int) strlen(corLdCoreVocab);

  return 0;
}



// -----------------------------------------------------------------------------
//
// corLdCleanup -
//
void corLdCleanup(void)
{
  if (corLdInitialized == false)
    return;

  pthread_mutex_destroy(&corLdGlobalCache.mutex);
  memset(&corLdGlobalCache, 0, sizeof(corLdGlobalCache));
  corLdCoreContextP  = NULL;
  corLdCorePristineP = NULL;
  corLdCoreUrl       = CORLD_CORE_CONTEXT_URL;
  corePrefixN        = 0;
  corLdDownloadFn    = NULL;
  corLdErrorFn       = NULL;
  corLdInitialized   = false;
  corLdCoreVocab     = NULL;
  corLdCoreVocabLen  = 0;
  coreItemV          = NULL;
  coreItemCount      = 0;
}
