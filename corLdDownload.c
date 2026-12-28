//
// FILE            corLdDownload.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                 // bool, true, false
#include <stdlib.h>                                  // free
#include <string.h>                                  // strlen, memset

#include "corAlloc/CorAlloc.h"                       // CorAlloc
#include "corAlloc/corAlloc.h"                       // corAlloc
#include "corAlloc/corAllocBufferInit.h"             // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"            // corAllocBufferReset
#include "corAlloc/corAllocStrdup.h"                 // corAllocStrdup
#include "corTree/CorNode.h"                         // CorNode
#include "corJson/corJsonParse.h"                    // corJsonParse
#include "corTree/corTreeLookup.h"                   // corTreeLookup
#include "corJson/corJsonCreate.h"                   // corJsonCreate
#include "corJsonld/CorLdContext.h"                     // CorLdContext
#include "corJsonld/corLdTraceLevels.h"                // CorLdTDownload
#include "corJsonld/CorLdContextCache.h"               // CorLdContextCache (for corLdCacheGet()->kaP)
#include "corJsonld/corLdCache.h"                      // corLdCacheLookup, corLdCacheInsert
#include "corJsonld/corLdContextParse.h"               // corLdContextFromObject, corLdContextFromTree
#include "corJsonld/corLdInit.h"                       // CorLdDownloadFunction, CORLD_CORE_CONTEXT_URL
#include "corJsonld/corLdDownload.h"                   // Own interface



// -----------------------------------------------------------------------------
//
// corLdCoreUrlGet - defined in corLdInit.c
//
extern const char* corLdCoreUrlGet(void);



// -----------------------------------------------------------------------------
//
// isOlderNgsildCoreUrl -
//
// True when `url` matches a known NGSI-LD core context URL that is NOT
// the broker's configured core. The other versions of the core are
// recognised by URL prefix; the broker treats them as no-ops for
// expansion while still caching the URL for GET /jsonldContexts/{id}.
//
static bool isOlderNgsildCoreUrl(const char* url)
{
  // The broker's configured core runs through the normal path (it gets
  // coreContextRewriteToShort applied at corLdInit time).
  if (strcmp(url, corLdCoreUrlGet()) == 0)
    return false;

  // Canonical etsi.org core URLs accepted as the older-core no-op:
  //   https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context.jsonld         (unversioned)
  //   https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v<X>.<Y>.jsonld
  //
  // The earlier `*` wildcard let `ngsi-ld-core-context-non-existing.jsonld`
  // (used by ETSI 043_01 to verify LdContextNotAvailable) slip through and
  // get cached as an empty no-op core, so the request silently succeeded
  // instead of returning 504. Stricter check: require either a clean
  // ".jsonld" right after the prefix, or "-v<digit>+.<digit>+.jsonld".
  static const char* kPrefix = "https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context";
  size_t prefixLen = strlen(kPrefix);

  if (strncmp(url, kPrefix, prefixLen) != 0)
    return false;

  const char* tail = url + prefixLen;
  if (strcmp(tail, ".jsonld") == 0)
    return true;

  if (tail[0] != '-' || tail[1] != 'v')
    return false;
  tail += 2;
  if (*tail < '0' || *tail > '9')
    return false;
  while (*tail >= '0' && *tail <= '9') tail++;
  if (*tail != '.')
    return false;
  tail++;
  if (*tail < '0' || *tail > '9')
    return false;
  while (*tail >= '0' && *tail <= '9') tail++;
  return strcmp(tail, ".jsonld") == 0;
}



// -----------------------------------------------------------------------------
//
// corLdIsCoreContextUrl - see header.
//
bool corLdIsCoreContextUrl(const char* url)
{
  if (url == NULL)
    return false;

  CorLdContext* coreP = corLdCoreContext();
  if (coreP != NULL && coreP->url != NULL && strcmp(url, coreP->url) == 0)
    return true;

  if (strcmp(url, corLdCoreUrlGet()) == 0)
    return true;

  return isOlderNgsildCoreUrl(url);
}



// -----------------------------------------------------------------------------
//
// corLdDownloadGet - defined in corLdInit.c
//
extern CorLdDownloadFunction corLdDownloadGet(void);
extern CorLdErrorFunction    corLdErrorGet(void);



// -----------------------------------------------------------------------------
//
// corLdCacheDownloadingAdd/Remove - defined in corLdCache.c
//
extern int  corLdCacheDownloadingAdd(const char* url);
extern void corLdCacheDownloadingRemove(const char* url);



// -----------------------------------------------------------------------------
//
// ownContext - corLdSetOwnContext's function; NULL: none
//
static CorLdOwnContextFunction ownContext = NULL;



// -----------------------------------------------------------------------------
//
// corLdSetOwnContext -
//
void corLdSetOwnContext(CorLdOwnContextFunction fn)
{
  ownContext = fn;
}



// -----------------------------------------------------------------------------
//
// corLdContextFromTreeAt - defined in corLdContextParse.c
//
extern CorLdContext* corLdContextFromTreeAt(CorNode* contextNode, CorAlloc* kaP, const char* baseUrl, int depth);



// -----------------------------------------------------------------------------
//
// downloadedContext - the context of a downloaded document: 'atContextP' is its @context member
//
// An @context that is a string - the URL of another one - is an array of that one: the document keeps its own URL and its
// own place in the cache.
//
static CorLdContext* downloadedContext(CorNode* atContextP, CorAlloc* kaP, const char* url, int depth)
{
  if (atContextP->type == CorObject)
    return corLdContextFromObject(atContextP, kaP, url);

  if (atContextP->type == CorString)
  {
    CorNode element = *atContextP;
    CorNode array;

    element.name = NULL;
    element.next = NULL;

    memset(&array, 0, sizeof(array));
    array.type       = CorArray;
    array.value.head = &element;
    array.value.tail = &element;

    return corLdContextFromTreeAt(&array, kaP, url, depth);
  }

  return corLdContextFromTreeAt(atContextP, kaP, url, depth);
}



// -----------------------------------------------------------------------------
//
// contextDownload - download an @context document and build its context, in storeP
//
// storeP frees nothing before the process ends, so it gets only what stays: the document is parsed, and its context built a
// first time, in an allocator of this function's own. A document that is no valid @context costs storeP nothing.
//
static CorLdContext* contextDownload(const char* url, CorAlloc* storeP, int depth)
{
  CorLdDownloadFunction downloadFn = corLdDownloadGet();

  if (downloadFn == NULL)
    return NULL;

  int   statusCode = 0;
  char* body       = downloadFn(url, &statusCode);

  if (body == NULL)
    return NULL;

  if (statusCode != 200)
  {
    free(body);
    return NULL;
  }

  CorAlloc scratch;
  char     scratchBuf[256];

  corAllocBufferInit(&scratch, scratchBuf, sizeof(scratchBuf), 16 * 1024, NULL, "@context download");

  //
  // corJsonParse is destructive: it gets a copy, 'body' stays as downloaded, for GET /jsonldContexts/{id}
  //
  CorLdContext* contextP   = NULL;
  CorJson       corJson;
  CorJson*      corJsonP   = corJsonCreate(&corJson, &scratch);
  char*         copy       = corAllocStrdup(&scratch, body);
  CorNode*      documentP  = (copy != NULL) ? corJsonParse(corJsonP, copy) : NULL;
  CorNode*      atContextP = (documentP != NULL) ? corTreeLookup(documentP, "@context") : NULL;

  if ((atContextP != NULL) && (downloadedContext(atContextP, &scratch, url, depth) != NULL))
    contextP = downloadedContext(atContextP, storeP, url, depth);

  if (contextP != NULL)
  {
    if (contextP->url == NULL)
      contextP->url = corAllocStrdup(storeP, url);

    contextP->id   = contextP->url;
    contextP->body = corAllocStrdup(storeP, body);

    //
    // A context downloaded via URL is Cached (§ 13.1: "contexts that
    // have been cached as a side effect of processing API operations").
    // ImplicitlyCreated is reserved for inline-object @contexts the
    // broker wraps and assigns its own URL — those flows set kind on
    // their own.
    //
    contextP->kind = CorLdKindCached;

    corLdCacheInsert(contextP);
  }

  corAllocBufferReset(&scratch, false);
  free(body);

  return contextP;
}



// -----------------------------------------------------------------------------
//
// corLdContextFromUrlAt - corLdContextFromUrl, 'depth' downloads down
//
CorLdContext* corLdContextFromUrlAt(const char* url, CorAlloc* kaP, int depth)
{
  if (url == NULL)
    return NULL;

  //
  // Cached contexts need to outlive the request — each request arena gets
  // reset/reused, so storing CorLdContext pointers that reference request-
  // scoped memory leaves the cache with dangling fields. Use the
  // process-lifetime cache allocator for anything that will be inserted.
  //
  extern CorLdContextCache* corLdCacheGet(void);
  CorAlloc* storeP = corLdCacheGet()->kaP;
  if (storeP == NULL)
    storeP = kaP;

  //
  // Step 1: Check cache
  //
  CorLdContext* contextP = corLdCacheLookup(url);

  if (contextP != NULL)
    return contextP;

  //
  // Older NGSI-LD core context URL (v1.0–v1.8 / unversioned) — do NOT
  // download. The broker runs its own embedded core; older variants
  // would otherwise fight it for ownership of "value" / "object" / etc.
  // and break the canonical short-form invariant. Insert a stub
  // CorLdContext flagged as `ignored`, with no body — `GET
  // /jsonldContexts/{id}` will still find it (the URL is what
  // identifies it), expansion / compaction skip it.
  //
  if (isOlderNgsildCoreUrl(url))
  {
    contextP        = (CorLdContext*) corAlloc(storeP, sizeof(CorLdContext));
    if (contextP == NULL)
      return NULL;
    memset(contextP, 0, sizeof(CorLdContext));
    contextP->url     = corAllocStrdup(storeP, url);
    contextP->id      = contextP->url;
    contextP->kind    = CorLdKindImplicit;
    contextP->ignored = true;
    corLdCacheInsert(contextP);
    return contextP;
  }

  //
  // One of the application's own URLs: its context, never a download of it (corLdSetOwnContext)
  //
  if (ownContext != NULL)
  {
    bool own = false;

    contextP = ownContext(url, &own);

    if (own)
      return contextP;
  }

  //
  // An @context that names another, that names another ... - and every one of them a URL never seen before: no cycle, and no
  // end. (JSON-LD 1.1 API, § 4.1.2, step 5.2.3: 'context overflow'.)
  //
  if (depth >= 10)
  {
    CorLdErrorFunction errorFn = corLdErrorGet();

    if (errorFn != NULL)
      errorFn(400, "Invalid @context", "more than 10 levels of @contexts that refer to other @contexts by URL");

    return NULL;
  }

  //
  // Step 2: Check if another thread is downloading this URL
  //
  // If so, look in the cache until it lands. If that download fails, the URL is no longer taken, and this thread downloads
  // it itself.
  //
  int downloadState;
  int tries = 0;

  while ((downloadState = corLdCacheDownloadingAdd(url)) == CORLD_DOWNLOAD_OTHER)
  {
    if (++tries > 150)
      return NULL;

    corLdSleepMs(20);                         // a sleep that yields, on coroutines (corLdConcurrencySet)

    contextP = corLdCacheLookup(url);
    if (contextP != NULL)
      return contextP;
  }

  //
  // A cyclic @context - this very thread is already downloading this URL, and has
  // recursed back into it through the members of an array @context. There is
  // nothing to wait for: the download that would end the wait is the call that is
  // now asking. Waiting anyway costs the full deadline (three seconds of a request
  // thread) and then fails just the same.
  //
  if (downloadState == CORLD_DOWNLOAD_CYCLE)
  {
    //
    // Reported as 400 and not as "could not be retrieved": this @context WAS
    // retrieved, and so was the one that references it back - they are simply
    // not usable together. JSON-LD 1.1 keeps the two apart the same way (a
    // 'remote contexts' array to detect cyclical inclusions, distinct from
    // 'loading remote context failed'), and only one of the two answers tells
    // the client something it can act on.
    //
    CorLdErrorFunction errorFn = corLdErrorGet();

    if (errorFn != NULL)
      errorFn(400, "Cyclic @context", url);

    return NULL;
  }

  //
  // Step 3: Download it - unless another thread did, between the look in the cache and the claim of the URL
  //
  contextP = corLdCacheLookup(url);

  if (contextP == NULL)
    contextP = contextDownload(url, storeP, depth + 1);

  corLdCacheDownloadingRemove(url);

  return contextP;
}



// -----------------------------------------------------------------------------
//
// corLdContextFromUrl -
//
CorLdContext* corLdContextFromUrl(const char* url, CorAlloc* kaP)
{
  return corLdContextFromUrlAt(url, kaP, 0);
}
