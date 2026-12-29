//
// FILE            corLdDownloadTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <unistd.h>                     // usleep

#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdDownload.h"

#include "mocks.h"                      // corAllocMock, mallocMock
#include "testJsonld.h"                 // testInit, testWeb

extern CorLdContextCache* corLdCacheGet(void);
extern int                corLdCacheDownloadingAdd(const char* url);
extern void               corLdCacheDownloadingRemove(const char* url);

#define V1  "https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context"


static CorLdContext* get(const char* url)
{
  return corLdContextFromUrl(url, &testArena);
}


COR_TEST(anObject)
{
  testInit();
  testWeb("http://a.org/c", "{'x': 1, '@context': {'a': 'http://a.org/a'}, 'y': 2}");

  CorLdContext* contextP = get("http://a.org/c");
  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
  COR_CHECK_STR(contextP->url, "http://a.org/c");
  COR_CHECK_STR(contextP->id, "http://a.org/c");
  COR_CHECK_INT(contextP->kind, CorLdKindCached);
  COR_CHECK_STR(contextP->body, testQuotes("{'x': 1, '@context': {'a': 'http://a.org/a'}, 'y': 2}"));
  COR_CHECK(get("http://a.org/c") == contextP);
  COR_CHECK(get("https://a.org/c") == contextP);
  COR_CHECK_INT(testDownloads("http://a.org/c"), 1);
}


COR_TEST(anArray)
{
  testInit();
  testWeb("http://a.org/x/c", "{'@context': ['sub', '../d', {'b': 'http://a.org/b'}]}");
  testWeb("http://a.org/x/sub", "{'@context': {'a': 'http://a.org/a'}}");
  testWeb("http://a.org/d", "{'@context': null}");

  CorLdContext* contextP = get("http://a.org/x/c");
  COR_CHECK_INT(contextP->contexts, 3);
  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
  COR_CHECK_STR(testExpand(contextP, "b"), "http://a.org/b");
  COR_CHECK_STR(contextP->url, "http://a.org/x/c");
  COR_CHECK_STR(contextP->id, "http://a.org/x/c");
  COR_CHECK(get("http://a.org/x/sub") == contextP->contextV[0]);
  COR_CHECK(get("http://a.org/x/c") == contextP);
  COR_CHECK_STR(contextP->contextV[1]->url, "http://a.org/d");          // "@context": null - an empty one
}


COR_TEST(theUrlOfAnother)                                               // cached under both URLs
{
  testInit();
  testWeb("http://a.org/x/c", "{'@context': '/d', 'z': 1}");
  testWeb("http://a.org/d", "{'@context': {'a': 'http://a.org/a'}}");

  CorLdContext* contextP = get("http://a.org/x/c");
  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
  COR_CHECK_STR(contextP->url, "http://a.org/x/c");
  COR_CHECK(get("http://a.org/x/c") == contextP);
  COR_CHECK_INT(testDownloads("http://a.org/x/c"), 1);
  COR_CHECK_INT(testDownloads("http://a.org/d"), 1);
}


COR_TEST(cycles)
{
  testInit();
  testWeb("http://a.org/self", "{'@context': 'http://a.org/self'}");
  testWeb("http://a.org/selfArray", "{'@context': [{}, 'selfArray']}");
  testWeb("http://a.org/1", "{'@context': '2'}");
  testWeb("http://a.org/2", "{'@context': ['3']}");
  testWeb("http://a.org/3", "{'@context': '1'}");
  testWeb("http://a.org/4", "{'@context': ['5']}");
  testWeb("http://a.org/5", "{'@context': ['4']}");

  const char* urlV[] = { "http://a.org/self", "http://a.org/selfArray", "http://a.org/1", "http://a.org/2", "http://a.org/4" };

  for (int ix = 0; ix < 5; ix++)
  {
    testErrors = 0;
    COR_CHECK(get(urlV[ix]) == NULL);
    COR_CHECK_INT(testErrors, 1);
    COR_CHECK_INT(testErrorStatus, 400);
    COR_CHECK_STR(testErrorTitle, "Cyclic @context");
    COR_CHECK_STR(testErrorDetail, urlV[ix]);
    COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
  }
  COR_CHECK_INT(testDownloads("http://a.org/self"), 1);

  corLdCleanup();                                                       // nobody to report to
  corLdInit(&testStore, NULL, testDownload, NULL);
  COR_CHECK(get("http://a.org/self") == NULL);
}


static int endless = 0;

static char* endlessDownload(const char* url, int* statusCodeP)         // every document refers to one never seen before
{
  char* body = malloc(64);

  snprintf(body, 64, "{\"@context\": [\"http://a.org/%d\"]}", ++endless);
  *statusCodeP = 200;
  return body;
}

COR_TEST(noEnd)
{
  corLdInit(&testStore, NULL, endlessDownload, testError);
  COR_CHECK(get("http://a.org/0") == NULL);
  COR_CHECK_INT(endless, 10);
  COR_CHECK_INT(testErrorStatus, 400);
  COR_CHECK_STR(testErrorTitle, "Invalid @context");

  corLdCleanup();
  corLdInit(&testStore, NULL, endlessDownload, NULL);
  COR_CHECK(get("http://a.org/0") == NULL);
}


COR_TEST(tenLevels)
{
  static char urlV[10][32];
  static char bodyV[10][64];

  testInit();
  for (int ix = 0; ix < 10; ix++)
  {
    snprintf(urlV[ix], sizeof(urlV[ix]), "http://a.org/%d", ix);
    snprintf(bodyV[ix], sizeof(bodyV[ix]), (ix < 9) ? "{'@context': '%d'}" : "{'@context': {'a': 'http://a.org/a'}}", ix + 1);
    testWeb(urlV[ix], bodyV[ix]);
  }
  COR_CHECK_STR(testExpand(get("http://a.org/0"), "a"), "http://a.org/a");
}


COR_TEST(notAContext)                                                   // and the store does not grow: whoever asks can ask for ever
{
  const char* bodyV[] = { "", "['a", "not json", "5", "'text'", "[]", "[{'@context': {}}]", "{}", "{'a': 1}", "{'@context': 5}", "{'@context': {'a': 5}}",
                          "{'@context': [{'a': 'http://a.org/a'}, 'http://a.org/none']}", "{'@context': 'http://a.org/none'}",
                          "{'@context': {'a': 'http://a.org/a', 'b': {'@context': {}}}}" };
  static char urlV[14][32];

  testInit();
  unsigned long long used = testStore.bytesUsed;

  for (int ix = 0; ix < 14; ix++)
  {
    snprintf(urlV[ix], sizeof(urlV[ix]), "http://a.org/%d", ix);
    testWeb(urlV[ix], bodyV[ix]);
    COR_CHECK(get(urlV[ix]) == NULL);
    COR_CHECK_INT(testDownloads(urlV[ix]), 1);
  }

  COR_CHECK_INT(testStore.bytesUsed - used, 0);
  COR_CHECK_INT(corLdCacheGet()->count, 1);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}


COR_TEST(failedDownloads)
{
  testInit();
  testWeb("http://a.org/404", "{'@context': {}}");
  testDocumentV[0].status = 404;
  testWeb("http://a.org/nobody", NULL);

  COR_CHECK(get("http://a.org/404") == NULL);
  COR_CHECK(get("http://a.org/nobody") == NULL);
  COR_CHECK(get("http://a.org/unknown") == NULL);
  COR_CHECK(get(NULL) == NULL);
  COR_CHECK_INT(testErrors, 0);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);

  testDocumentV[0].status = 200;                                        // not remembered
  COR_CHECK(get("http://a.org/404") != NULL);
}


COR_TEST(noDownloadFunction)
{
  corLdInit(&testStore, NULL, NULL, NULL);
  COR_CHECK(get("http://a.org/c") == NULL);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}


COR_TEST(coreUrls)
{
  struct { const char* url; bool core; } caseV[] =
  {
    { V1 ".jsonld", true },         { V1 "-v1.9.jsonld", true },   { V1 "-v1.8.jsonld", true },  { V1 "-v12.34.jsonld", true },
    { V1 "-v1.jsonld", false },     { V1 "-v.1.jsonld", false },   { V1 "-v1..jsonld", false },  { V1 "-v1.x.jsonld", false },
    { V1 "-v1x.jsonld", false },
    { V1 "-x1.8.jsonld", false },   { V1 "-v1.8.jsonldx", false }, { V1 "-non-existing.jsonld", false }, { V1, false }, { V1 "-", false }, { V1 "-v", false },
    { "http://a.org/c", false },    { "", false },                 { NULL, false }
  };

  for (int initialized = 0; initialized < 2; initialized++)
  {
    for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix++)
      COR_CHECK_INT(corLdIsCoreContextUrl(caseV[ix].url), caseV[ix].core);
    testInit();
  }
}


COR_TEST(otherVersionsOfTheCore)                                        // known, never downloaded, ignored
{
  testInit();
  testWeb(V1 "-v1.8.jsonld", "{'@context': {'a': 'http://a.org/a'}}");

  CorLdContext* contextP = get(V1 "-v1.8.jsonld");
  COR_CHECK(contextP->ignored == true);
  COR_CHECK_STR(contextP->url, V1 "-v1.8.jsonld");
  COR_CHECK_STR(testExpand(contextP, "a"), VOCAB "a");
  COR_CHECK(get(V1 "-v1.8.jsonld") == contextP);
  COR_CHECK(get(CORLD_CORE_CONTEXT_URL) == corLdCoreContext());
  COR_CHECK_INT(testDownloads(V1 "-v1.8.jsonld"), 0);
}


static CorLdContext own;

static CorLdContext* ownContext(const char* url, bool* ownP)
{
  *ownP = (strncmp(url, "http://me/", 10) == 0);
  return (strcmp(url, "http://me/1") == 0) ? &own : NULL;
}

COR_TEST(theApplicationsOwn)
{
  testInit();
  testWeb("http://a.org/c", "{'@context': {}}");
  testWeb("http://me/2", "{'@context': {}}");
  corLdSetOwnContext(ownContext);

  COR_CHECK(get("http://me/1") == &own);
  COR_CHECK(get("http://me/2") == NULL);
  COR_CHECK(get("http://a.org/c") != NULL);
  COR_CHECK_INT(testDownloads("http://me/2"), 0);
}


COR_TEST(withoutAStore)                                                 // not initialized: in the caller's allocator
{
  COR_CHECK(get(V1 ".jsonld")->ignored == true);
  COR_CHECK(testArena.bytesUsed > 0);
  COR_CHECK_INT(testStore.bytesUsed, 0);
}


#if defined(__linux__)    // mocks
static int left = 0;                                                    // allocations until corAlloc fails

static char* allocUntil(CorAlloc* kaP, unsigned long long size)
{
  return (left-- > 0) ? __real_corAlloc(kaP, size) : NULL;
}

COR_TEST(outOfMemory)                                                   // at every allocation in turn: nothing in the cache but what is whole
{
  testInit();
  testWeb("http://a.org/c", "{'@context': [{'a': {'@id': 'http://a.org/a', '@type': '@id'}}]}");

  CorLdContext* contextP;
  int           blocks = 0;

  do
  {
    left         = blocks++;
    corAllocMock = allocUntil;
    contextP     = get("http://a.org/c");
    corAllocMock = NULL;
    COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);

    if (contextP != NULL)
    {
      COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
      corLdCacheRemove("http://a.org/c");
    }
  } while ((blocks < 100) && ((contextP == NULL) || (contextP->body == NULL)));

  COR_CHECK((blocks > 20) && (blocks < 100));

  corAllocMock = allocUntil;
  left         = 0;
  COR_CHECK(get(V1 "-v1.8.jsonld") == NULL);
}
#endif  // mocks


//
// Threads
//
static int           slow     = 0;                                      // milliseconds a download takes
static int           failures = 0;                                      // downloads that fail before one succeeds

static char* slowDownload(const char* url, int* statusCodeP)
{
  usleep(slow * 1000);

  pthread_mutex_lock(&testMutex);
  bool fails = (failures > 0);
  if (fails)
    --failures;
  pthread_mutex_unlock(&testMutex);

  if (fails)
  {
    *statusCodeP = 500;
    return NULL;
  }

  return testDownload(url, statusCodeP);
}

typedef struct Asker
{
  const char*    url;
  CorLdContext*  contextP;
  char           expanded[64];
} Asker;

static void* ask(void* arg)
{
  Asker*   askerP = arg;
  CorAlloc ka;
  char     buf[256];

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "asker");
  askerP->contextP = corLdContextFromUrl(askerP->url, &ka);
  snprintf(askerP->expanded, sizeof(askerP->expanded), "%s", corLdExpand(askerP->contextP, "a", &ka, NULL, NULL));
  corLdCompact(askerP->contextP, "http://a.org/b", &ka);
  corAllocBufferReset(&ka, false);

  return NULL;
}

static void askAll(Asker* askerV, int askers)
{
  pthread_t threadV[64];

  for (int ix = 0; ix < askers; ix++)
    pthread_create(&threadV[ix], NULL, ask, &askerV[ix]);
  for (int ix = 0; ix < askers; ix++)
    pthread_join(threadV[ix], NULL);
}


COR_TEST(manyThreadsOneContext)                                         // one download
{
  Asker askerV[16] = {};

  corLdInit(&testStore, NULL, slowDownload, testError);
  testWeb("http://a.org/c", "{'@context': 'd'}");
  testWeb("http://a.org/d", "{'@context': {'a': 'http://a.org/a'}}");
  slow = 60;

  for (int ix = 0; ix < 16; ix++)
    askerV[ix].url = "http://a.org/c";
  askAll(askerV, 16);

  for (int ix = 0; ix < 16; ix++)
  {
    COR_CHECK(askerV[ix].contextP == askerV[0].contextP);
    COR_CHECK_STR(askerV[ix].expanded, "http://a.org/a");
  }
  COR_CHECK_INT(testDownloads("http://a.org/c"), 1);
  COR_CHECK_INT(testDownloads("http://a.org/d"), 1);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}


COR_TEST(manyThreadsManyContexts)                                       // more than the list of downloads has room for
{
  static char urlV[40][32];
  static char bodyV[40][256];
  Asker       askerV[40] = {};

  corLdInit(&testStore, NULL, slowDownload, testError);
  testWeb("http://a.org/shared", "{'@context': {'s': 'http://a.org/s'}}");
  slow = 5;

  for (int ix = 0; ix < 40; ix++)
  {
    snprintf(urlV[ix], sizeof(urlV[ix]), "http://a.org/c%d", ix);
    snprintf(bodyV[ix], sizeof(bodyV[ix]), "{'@context': ['shared', {'a': 'ex:%d', 'ex': 'http://x.org/'}, {'b': 'http://a.org/b'}]}", ix);
    testWeb(urlV[ix], bodyV[ix]);
    askerV[ix].url = urlV[ix];
  }
  askAll(askerV, 40);

  for (int ix = 0; ix < 40; ix++)
  {
    char expected[32];

    snprintf(expected, sizeof(expected), "http://x.org/%d", ix);
    COR_CHECK_STR(askerV[ix].expanded, expected);
    COR_CHECK_STR((askerV[ix].contextP != NULL) ? askerV[ix].contextP->url : NULL, urlV[ix]);
  }
  COR_CHECK_INT(corLdCacheGet()->count, 42);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}


COR_TEST(theDownloadWaitedForFails)                                     // the next in line tries, at once
{
  Asker askerV[4] = {};

  corLdInit(&testStore, NULL, slowDownload, testError);
  testWeb("http://a.org/c", "{'@context': {'a': 'http://a.org/a'}}");
  slow     = 50;
  failures = 1;

  for (int ix = 0; ix < 4; ix++)
    askerV[ix].url = "http://a.org/c";
  askAll(askerV, 4);

  int failed = 0;
  for (int ix = 0; ix < 4; ix++)
    failed += (askerV[ix].contextP == NULL);

  COR_CHECK_INT(failed, 1);
  COR_CHECK_INT(testDownloads("http://a.org/c"), 1);
}


static uintptr_t otherOwner(void)
{
  static uintptr_t owner = 1;

  return ++owner;                                                       // everybody is somebody else
}

static int sleeps  = 0;
static int landsAt = 0;

static void sleepMs(int ms)
{
  ++sleeps;
  COR_CHECK_INT(ms, 20);

  if (sleeps == landsAt)
  {
    own.url = "http://a.org/taken";
    corLdCacheInsert(&own);
  }
}

COR_TEST(waiting)                                                       // three seconds at most
{
  testInit();
  testWeb("http://a.org/taken", "{'@context': {}}");
  corLdConcurrencySet(otherOwner, sleepMs);
  corLdCacheDownloadingAdd("http://a.org/taken");

  COR_CHECK(get("http://a.org/taken") == NULL);
  COR_CHECK_INT(sleeps, 150);

  sleeps  = 0;
  landsAt = 7;
  COR_CHECK(get("http://a.org/taken") == &own);
  COR_CHECK_INT(sleeps, 7);
  COR_CHECK_INT(testDownloads("http://a.org/taken"), 0);
}


static uintptr_t insertingOwner(void)                                   // called when the URL is claimed: the context lands just before
{
  own.url = "http://a.org/late";
  corLdCacheInsert(&own);
  return 1;
}

COR_TEST(landsBetweenLookAndClaim)
{
  testInit();
  testWeb("http://a.org/late", "{'@context': {}}");
  corLdConcurrencySet(insertingOwner, NULL);

  COR_CHECK(get("http://a.org/late") == &own);
  COR_CHECK_INT(testDownloads("http://a.org/late"), 0);
  COR_CHECK_INT(corLdCacheGet()->downloadCount, 0);
}
