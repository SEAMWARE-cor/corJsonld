//
// FILE            corLdCacheTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdCache.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit

extern CorLdContextCache* corLdCacheGet(void);
extern int                corLdCacheDownloadingAdd(const char* url);
extern void               corLdCacheDownloadingRemove(const char* url);


static CorLdContext* add(const char* id, const char* url, CorLdContextKind kind, double usedAt)
{
  CorLdContext* contextP = (CorLdContext*) corAlloc(&testStore, sizeof(CorLdContext));

  contextP->id   = corAllocStrdup(&testStore, id);
  contextP->url  = corAllocStrdup(&testStore, url);
  contextP->kind = kind;
  corLdCacheInsert(contextP);
  if (usedAt != 0)
    contextP->usedAt = usedAt;

  return contextP;
}

static int cached(void)                                                 // the entries, counted; -1 if the count is wrong
{
  int n = 0;

  for (CorLdContext* contextP = corLdCacheGet()->first; contextP != NULL; contextP = contextP->next)
    ++n;

  return (n == corLdCacheGet()->count) ? n : -1;
}


COR_TEST(lookup)
{
  testInit();                                                           // the core context is one entry
  CorLdContext* urlP    = add("http://a.org/c", "http://a.org/c", CorLdKindCached, 5);
  CorLdContext* hostedP = add("urn:c:1", NULL, CorLdKindHosted, 0);
  CorLdContext* noIdP   = add(NULL, "https://b.org/c", CorLdKindCached, 0);

  COR_CHECK(corLdCacheLookup("http://a.org/c") == urlP);
  COR_CHECK(urlP->usedAt > 1700000000);
  COR_CHECK(corLdCacheLookup("https://a.org/c") == urlP);               // http and https: the same @context
  COR_CHECK(corLdCacheLookup("http://b.org/c") == noIdP);
  COR_CHECK(corLdCacheLookup("urn:c:1") == hostedP);
  COR_CHECK(corLdCacheLookup("urn:c:2") == NULL);
  COR_CHECK(corLdCacheLookup(NULL) == NULL);
  COR_CHECK(corLdCacheLookup(CORLD_CORE_CONTEXT_URL) == corLdCoreContext());
  COR_CHECK_INT(cached(), 4);
}


COR_TEST(insertTwice)                                                   // the first one stays
{
  testInit();
  CorLdContext* firstP = add("http://a.org/c", "http://a.org/c", CorLdKindCached, 0);

  add("https://a.org/c", "https://a.org/c", CorLdKindCached, 0);
  add(NULL, "http://a.org/c", CorLdKindCached, 0);
  corLdCacheInsert(NULL);
  add(NULL, NULL, CorLdKindCached, 0);
  COR_CHECK_INT(cached(), 2);
  COR_CHECK(corLdCacheLookup("http://a.org/c") == firstP);
}


COR_TEST(theOneUsedLongestAgoGoes)
{
  testInit();
  corLdCacheGet()->maxEntries = 3;

  add("a", NULL, CorLdKindCached, 30);
  add("b", NULL, CorLdKindCached, 10);
  add("c", NULL, CorLdKindCached, 20);
  add("d", NULL, CorLdKindCached, 40);                                  // b
  COR_CHECK(corLdCacheLookup("b") == NULL);
  COR_CHECK_INT(cached(), 4);

  add("e", NULL, CorLdKindCached, 5);                                   // c
  add("f", NULL, CorLdKindCached, 50);                                  // e, the first of the list
  COR_CHECK(corLdCacheLookup("e") == NULL);
  COR_CHECK(corLdCacheLookup("c") == NULL);
  COR_CHECK(corLdCacheLookup("a") != NULL);
  COR_CHECK_INT(cached(), 4);
}


COR_TEST(ofThoseUsedInTheSameSecondTheOldestGoes)
{
  testInit();
  corLdCacheGet()->maxEntries = 3;

  add("a", NULL, CorLdKindCached, 10);
  add("b", NULL, CorLdKindCached, 10);
  add("c", NULL, CorLdKindCached, 10);
  add("d", NULL, CorLdKindCached, 10);
  COR_CHECK(corLdCacheLookup("a") == NULL);
  COR_CHECK(corLdCacheLookup("c") != NULL);
}


COR_TEST(onlyWhatCanBeDownloadedAgainGoes)                              // TS 104-175 § 13.1: Hosted and ImplicitlyCreated are served on demand
{
  testInit();
  corLdCacheGet()->maxEntries = 2;
  corLdCoreContext()->usedAt  = 1;

  add("hosted", NULL, CorLdKindHosted, 2);
  add("implicit", NULL, CorLdKindImplicit, 3);
  corLdContextFromUrl("https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld", &testArena)->usedAt = 4;

  for (int ix = 0; ix < 10; ix++)
  {
    char id[16];

    snprintf(id, sizeof(id), "c%d", ix);
    add(id, NULL, CorLdKindCached, 100 + ix);
  }

  COR_CHECK_INT(cached(), 5);
  COR_CHECK(corLdCacheLookup("hosted") != NULL);
  COR_CHECK(corLdCacheLookup("implicit") != NULL);
  COR_CHECK(corLdCacheLookup(CORLD_CORE_CONTEXT_URL) == corLdCoreContext());
  COR_CHECK(corLdCacheLookup("https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld") == NULL);
  COR_CHECK(corLdCacheLookup("c8") != NULL);
  COR_CHECK(corLdCacheLookup("c9") != NULL);

  add("hosted2", NULL, CorLdKindHosted, 1);                             // and it pushes nobody out
  COR_CHECK_INT(cached(), 6);
}


COR_TEST(removal)
{
  testInit();
  CorLdContext* aP = add("a", NULL, CorLdKindCached, 0);
  CorLdContext* bP = add("b", "http://a.org/b", CorLdKindCached, 0);

  add("c", NULL, CorLdKindCached, 0);
  COR_CHECK(corLdCacheRemove("https://a.org/b") == bP);
  COR_CHECK(bP->next == NULL);
  COR_CHECK(corLdCacheRemove("b") == NULL);
  COR_CHECK(corLdCacheRemove(NULL) == NULL);
  COR_CHECK_INT(cached(), 3);
  COR_CHECK_STR(corLdCacheRemove("c")->id, "c");                        // the first of the list
  COR_CHECK(corLdCacheRemove("a") == aP);
  COR_CHECK_INT(cached(), 1);
}


COR_TEST(reapVolatile)
{
  testInit();
  double expiresAtV[] = { 10, 20, 0, 21, 5 };

  for (int ix = 0; ix < 5; ix++)
  {
    char id[2] = { 'a' + ix, 0 };

    CorLdContext* contextP = add(id, NULL, CorLdKindImplicit, 0);
    contextP->volatileCtx = true;
    contextP->expiresAt   = expiresAtV[ix];
  }
  add("f", NULL, CorLdKindImplicit, 0)->expiresAt = 1;                  // not volatile

  COR_CHECK_INT(corLdCacheReapVolatile(20), 3);
  COR_CHECK_INT(cached(), 4);
  COR_CHECK((corLdCacheLookup("c") != NULL) && (corLdCacheLookup("d") != NULL) && (corLdCacheLookup("f") != NULL));
  corLdCacheRemove("f");
  COR_CHECK_INT(corLdCacheReapVolatile(21), 1);                         // the first of the list
  COR_CHECK_INT(corLdCacheReapVolatile(1e12), 0);
}


COR_TEST(snapshot)
{
  CorLdContext** contextV = (CorLdContext**) &testArena;
  int            contexts = 7;

  corLdCacheSnapshot(&testArena, &contextV, &contexts);                 // empty
  COR_CHECK_INT(contexts, 0);
  COR_CHECK(contextV == NULL);

  testInit();
  CorLdContext* aP = add("a", NULL, CorLdKindCached, 0);
  corLdCacheSnapshot(&testArena, &contextV, &contexts);
  COR_CHECK_INT(contexts, 2);
  COR_CHECK(contextV[0] == aP);
  COR_CHECK(contextV[1] == corLdCoreContext());
}


#if defined(__linux__)    // mocks
static char* noMemory(CorAlloc* kaP, unsigned long long size)
{
  return NULL;
}

COR_TEST(snapshotOutOfMemory)
{
  CorLdContext** contextV = (CorLdContext**) &testArena;
  int            contexts = 7;

  testInit();
  corAllocMock = noMemory;
  corLdCacheSnapshot(&testArena, &contextV, &contexts);
  COR_CHECK_INT(contexts, 0);
  COR_CHECK(contextV == NULL);
}
#endif  // mocks


static uintptr_t owner = 1;

static uintptr_t ownerGet(void)
{
  return owner;
}

COR_TEST(downloading)
{
  testInit();
  corLdConcurrencySet(ownerGet, NULL);

  COR_CHECK_INT(corLdCacheDownloadingAdd("a"), CORLD_DOWNLOAD_MINE);
  COR_CHECK_INT(corLdCacheDownloadingAdd("a"), CORLD_DOWNLOAD_CYCLE);
  owner = 2;
  COR_CHECK_INT(corLdCacheDownloadingAdd("a"), CORLD_DOWNLOAD_OTHER);
  COR_CHECK_INT(corLdCacheDownloadingAdd("b"), CORLD_DOWNLOAD_MINE);

  corLdCacheDownloadingRemove("none");
  corLdCacheDownloadingRemove("a");                                     // b keeps its owner
  COR_CHECK_INT(corLdCacheDownloadingAdd("b"), CORLD_DOWNLOAD_CYCLE);
  COR_CHECK_INT(corLdCacheDownloadingAdd("a"), CORLD_DOWNLOAD_MINE);
}


COR_TEST(downloadingFull)                                               // go ahead, untracked
{
  static char urlV[CORLD_MAX_DOWNLOADING + 1][8];

  testInit();
  for (int ix = 0; ix <= CORLD_MAX_DOWNLOADING; ix++)
  {
    snprintf(urlV[ix], sizeof(urlV[ix]), "u%d", ix);
    COR_CHECK_INT(corLdCacheDownloadingAdd(urlV[ix]), CORLD_DOWNLOAD_MINE);
  }

  COR_CHECK_INT(corLdCacheGet()->downloadCount, CORLD_MAX_DOWNLOADING);
  COR_CHECK_INT(corLdCacheDownloadingAdd(urlV[CORLD_MAX_DOWNLOADING]), CORLD_DOWNLOAD_MINE);
  for (int ix = 0; ix <= CORLD_MAX_DOWNLOADING; ix++)
    corLdCacheDownloadingRemove(urlV[ix]);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}


static void* churn(void* arg)
{
  unsigned int seed = (unsigned int) (uintptr_t) arg;

  for (int ix = 0; ix < 500; ix++)
  {
    CorLdContext** contextV;
    CorAlloc       ka;
    char           buf[2048];
    char           id[16];
    int            contexts;

    corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "churn");
    seed = seed * 1103515245 + 12345;
    snprintf(id, sizeof(id), "c%d", (seed >> 16) % 30);

    switch ((seed >> 8) % 6)
    {
    case 0:  corLdCacheRemove(id);                              break;
    case 1:  corLdCacheReapVolatile(0);                         break;
    case 2:  corLdCacheSnapshot(&ka, &contextV, &contexts);     break;
    case 3:  corLdCacheLookup(id);                              break;
    default: add(id, NULL, CorLdKindCached, 0);                 break;
    }
    corAllocBufferReset(&ka, false);
  }

  return NULL;
}

COR_TEST(manyThreads)
{
  pthread_t threadV[8];

  testInit();
  corLdCacheGet()->maxEntries = 10;

  for (int ix = 0; ix < 8; ix++)
    pthread_create(&threadV[ix], NULL, churn, (void*) (uintptr_t) (ix + 1));
  for (int ix = 0; ix < 8; ix++)
    pthread_join(threadV[ix], NULL);

  COR_CHECK((cached() >= 1) && (cached() <= 11));
  COR_CHECK(corLdCacheLookup(CORLD_CORE_CONTEXT_URL) == corLdCoreContext());
}
