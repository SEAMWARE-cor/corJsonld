//
// FILE            corLdInitTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdInit.h"

#include "mocks.h"                      // corAllocMock, mallocMock
#include "testJsonld.h"                 // testInit, testWeb

extern CorLdContextCache* corLdCacheGet(void);

#define MIRROR  "http://a.org/core"


COR_TEST(embedded)
{
  COR_CHECK_INT(corLdInit(&testStore, CORLD_CORE_CONTEXT_URL, NULL, NULL), 0);

  CorLdContext* coreP = corLdCoreContext();
  COR_CHECK_STR(coreP->url, CORLD_CORE_CONTEXT_URL);
  COR_CHECK_INT(coreP->kind, CorLdKindCached);
  COR_CHECK(coreP->body != NULL);
  COR_CHECK_STR(corLdCoreVocab, VOCAB);
  COR_CHECK_INT(corLdCoreVocabLen, strlen(VOCAB));
  COR_CHECK_STR(contextItemLookup(coreP, "value")->id, "value");                  // the working copy: short
  COR_CHECK_STR(contextItemLookup(corLdCorePristine(), "value")->id, CORE "hasValue");
  COR_CHECK_STR(contextItemLookup(coreP, "type")->id, "@type");
  COR_CHECK_INT(corLdInit(&testStore, NULL, NULL, NULL), 0);                       // a second time: nothing
  COR_CHECK(corLdCoreContext() == coreP);
}


COR_TEST(termFlags)
{
  struct { const char* name; int flags; } caseV[] =
  {
    { "value",       KJF_VK_VALUE },       { "object",    KJF_VK_OBJECT },    { "languageMap", KJF_VK_LANGUAGEMAP }, { "vocab", KJF_VK_VOCAB },
    { "valueList",   KJF_VK_VALUELIST },   { "objectList", KJF_VK_OBJECTLIST }, { "json",      KJF_VK_JSON },
    { "type",        0 },                  { "observedAt", 0 },               { "expiresAt",   0 },                  { "unitCode", 0 },
    { "datasetId",   0 },                  { "valueType", 0 },                { "objectType",  0 },                  { "dateTimeValue", 0 },
    { "dateValue",   0 },                  { "timeValue", 0 }
  };
  CorLdCoreTerm termV[] = { { "dateTimeValue", NULL }, { "dateValue", NULL }, { "timeValue", NULL }, { NULL, NULL } };

  testInit();
  corLdCoreTermsAdd(termV, &testStore);

  for (int ix = 0; ix < 17; ix++)
    COR_CHECK_INT(contextItemLookup(corLdCoreContext(), caseV[ix].name)->flags, KJF_CORE_TERM | KJF_ATTR_TERM | (caseV[ix].flags << KJF_VK_SHIFT));
  COR_CHECK_INT(contextItemLookup(corLdCoreContext(), "id")->flags, KJF_CORE_TERM);
  COR_CHECK_INT(contextItemLookup(corLdCoreContext(), "entities")->flags, KJF_CORE_TERM);
}


COR_TEST(prefixes)
{
  testInit();
  int                    count;
  const CorLdCorePrefix* prefixV = corLdCorePrefixes(&count);
  int                    found   = 0;

  COR_CHECK_INT(count, 2);
  for (int ix = 0; ix < count; ix++)
  {
    found += (strcmp(prefixV[ix].name, "ngsi-ld") == 0) && (strcmp(prefixV[ix].id, CORE) == 0) && (prefixV[ix].idLen == strlen(CORE));
    found += (strcmp(prefixV[ix].name, "geojson") == 0) && (strcmp(prefixV[ix].id, "https://purl.org/geojson/vocab#") == 0);
  }
  COR_CHECK_INT(found, 2);
  COR_CHECK(corLdCorePrefixes(NULL) == prefixV);
}


COR_TEST(itemByIri)
{
  COR_CHECK(corLdCoreItemByIri(CORE "hasValue") == NULL);               // not initialized
  testInit();
  COR_CHECK_STR(corLdCoreItemByIri(CORE "hasValue")->name, "value");
  COR_CHECK(corLdCoreItemByIri(CORE "value") == NULL);
  COR_CHECK(corLdCoreItemByIri("value") == NULL);
  COR_CHECK(corLdCoreItemByIri(NULL) == NULL);
}


COR_TEST(aCoreFromElsewhere)
{
  testWeb(MIRROR, "{'@context': {'ngsi-ld': 'https://uri.etsi.org/ngsi-ld/', 'id': '@id', 'type': '@type', 'value': 'ngsi-ld:hasValue', 'gone': null,"
                  " 'plain': {'@type': '@id'}, 'proof': {'@id': 'ngsi-ld:proof', '@context': {}}, '@vocab': 'http://v.org/'}}");
  COR_CHECK_INT(corLdInit(&testStore, MIRROR, testDownload, testError), 0);

  COR_CHECK_INT(testErrors, 0);
  COR_CHECK_STR(corLdCoreVocab, "http://v.org/");
  COR_CHECK_STR(testExpand(NULL, "value"), "value");
  COR_CHECK_STR(testExpand(NULL, CORE "hasValue"), "value");
  COR_CHECK_STR(testCompact(NULL, CORE "hasValue"), "value");
  COR_CHECK_STR(testExpand(NULL, "ngsi-ld:hasValue"), "value");
  COR_CHECK_STR(testExpand(NULL, "speed"), "http://v.org/speed");
  COR_CHECK_STR(contextItemLookup(corLdCorePristine(), "plain")->id, "http://v.org/plain");
  COR_CHECK(testExpand(NULL, "gone") == NULL);
  COR_CHECK(corLdIsCoreContextUrl(MIRROR) == true);
  COR_CHECK(corLdContextFromUrl(MIRROR, &testArena) == corLdCoreContext());
}


COR_TEST(anotherVersionOfTheCore)                                       // the configured one is the core, the default one is then ignored
{
  static char url[] = "https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.8.jsonld";

  testWeb("https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.8.jsonld", "{'@context': {'value': '" CORE "hasValue', '@vocab': '" VOCAB "'}}");
  COR_CHECK_INT(corLdInit(&testStore, url, testDownload, testError), 0);
  memset(url, 'x', 10);                                                 // the caller's buffer is the caller's
  COR_CHECK_STR(testExpand(NULL, CORE "hasValue"), "value");
  COR_CHECK(corLdIsCoreContextUrl("https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.8.jsonld") == true);

  CorLdContext* contextP = corLdContextFromUrl(CORLD_CORE_CONTEXT_URL, &testArena);
  COR_CHECK((contextP != NULL) && (contextP->ignored == true));
}


COR_TEST(aCoreThatIsTheUrlOfAnother)
{
  testWeb(MIRROR, "{'@context': 'core2'}");
  testWeb("http://a.org/core2", "{'@context': {'value': '" CORE "hasValue', '@vocab': '" VOCAB "'}}");
  COR_CHECK_INT(corLdInit(&testStore, MIRROR, testDownload, testError), 0);
  COR_CHECK_STR(testExpand(NULL, CORE "hasValue"), "value");
  COR_CHECK_STR(testCompact(NULL, CORE "hasValue"), "value");
  COR_CHECK(corLdIsCoreContextUrl(MIRROR) == true);
  COR_CHECK(corLdIsCoreContextUrl("http://a.org/core2") == true);
}


COR_TEST(aCoreInAnArrayOfOne)
{
  testWeb(MIRROR, "{'@context': [{'value': '" CORE "hasValue', '@vocab': '" VOCAB "'}]}");
  COR_CHECK_INT(corLdInit(&testStore, MIRROR, testDownload, testError), 0);
  COR_CHECK_STR(testExpand(NULL, CORE "hasValue"), "value");
  COR_CHECK_STR(testCompact(NULL, CORE "hasValue"), "value");
}


COR_TEST(aCoreInParts)                                                  // an array; and more prefixes than there is room for
{
  char  body[2048];
  int   len = sprintf(body, "{'@context': [{'@vocab': '" VOCAB "', 'value': '" CORE "hasValue', 'p0': 'http://p.org/0/'},"
                            " 'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld', {'object': '" CORE "hasObject'");
  int   prefixes;

  for (int ix = 0; ix < 20; ix++)
    len += sprintf(&body[len], ", 'p%d': 'http://p.org/%d/'", ix, ix);
  strcpy(&body[len], "}]}");

  testWeb(MIRROR, body);
  COR_CHECK_INT(corLdInit(&testStore, MIRROR, testDownload, testError), 0);
  COR_CHECK_STR(testExpand(NULL, CORE "hasValue"), "value");
  COR_CHECK_STR(testExpand(NULL, CORE "hasObject"), "object");
  COR_CHECK_STR(testExpand(NULL, CORE "hasNothing"), CORE "hasNothing");
  COR_CHECK_STR(testCompact(NULL, CORE "hasValue"), "value");
  COR_CHECK_INT(contextItemLookup(corLdCoreContext(), "object")->flags, KJF_CORE_TERM | KJF_ATTR_TERM | (KJF_VK_OBJECT << KJF_VK_SHIFT));
  corLdCorePrefixes(&prefixes);
  COR_CHECK_INT(prefixes, 16);

  CorLdCoreTerm termV[] = { { "bridge", NULL }, { NULL, NULL } };
  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), 1);
  COR_CHECK_STR(testExpand(NULL, "bridge"), "bridge");
}


COR_TEST(noCore)                                                        // refused - as often as it is tried; and a good one after it is not
{
  testWeb(MIRROR, "{'@context': {'a': 'http://a.org/a'}}");             // no @vocab
  testWeb("http://a.org/bad", "{'@context': 5}");
  testWeb("http://a.org/empty", "{'@context': []}");
  testWeb("http://a.org/stub", "{'@context': [[], 'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld']}");

  const char* urlV[] = { MIRROR, "http://a.org/none", "http://a.org/bad", "http://a.org/empty", "http://a.org/stub" };

  for (int ix = 0; ix < 10; ix++)
  {
    COR_CHECK_INT(corLdInit(&testStore, urlV[ix / 2], testDownload, testError), -1);
    COR_CHECK(corLdCoreContext() == NULL);
    COR_CHECK(corLdCorePristine() == NULL);
  }

  COR_CHECK_INT(corLdInit(NULL, NULL, NULL, NULL), -1);
  testInit();
  COR_CHECK_STR(testExpand(NULL, "ngsi-ld:hasValue"), "value");
}


COR_TEST(cleanupAndAgain)                                               // nothing of the first life is left - its allocator is gone
{
  for (int life = 0; life < 3; life++)
  {
    CorAlloc* kaP = (CorAlloc*) malloc(sizeof(CorAlloc));
    char*     buf = (char*) malloc(1024);
    int       prefixes;

    corAllocBufferInit(kaP, buf, 1024, 16384, NULL, "life");
    COR_CHECK_INT(corLdInit(kaP, NULL, testDownload, testError), 0);
    COR_CHECK_STR(testExpand(NULL, "ngsi-ld:speed"), CORE "speed");
    COR_CHECK_STR(testCompact(NULL, VOCAB "location"), "ngsi-ld:default-context/location");
    corLdCorePrefixes(&prefixes);
    COR_CHECK_INT(prefixes, 2);

    corLdCleanup();
    corAllocBufferReset(kaP, false);
    free(buf);
    free(kaP);

    COR_CHECK(corLdCoreContext() == NULL);
    COR_CHECK(corLdCoreItemByIri(CORE "hasValue") == NULL);
    corLdCorePrefixes(&prefixes);
    COR_CHECK_INT(prefixes, 0);
    COR_CHECK(testContext("{'a': 5}") == NULL);
    COR_CHECK_INT(testErrors, 0);                                       // the error function is forgotten too
  }

  corLdCleanup();                                                       // nothing to clean up
}


COR_TEST(termsAdd)
{
  CorLdCoreTerm termV[] = { { "bridge", "@id" }, { "location", "@vocab" }, { "channel", NULL }, { NULL, NULL } };

  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), -1);              // not initialized
  testInit();
  COR_CHECK_INT(corLdCoreTermsAdd(NULL, &testStore), 0);
  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), 2);               // location is there
  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), 0);
  COR_CHECK_STR(contextItemLookup(corLdCoreContext(), "bridge")->type, "@id");
  COR_CHECK_STR(contextItemLookup(corLdCoreContext(), "location")->type, NULL);

  CorLdContext* contextP = testContext("{'bridge': 'http://a.org/bridge'}");
  COR_CHECK_STR(testExpand(contextP, "bridge"), "bridge");              // no @context redefines it
  COR_CHECK_STR(testCompact(contextP, "http://a.org/bridge"), "http://a.org/bridge");
}


COR_TEST(termIds)
{
  const char* nameV[300] = { NULL, "notACoreTerm" };
  const char* missing    = NULL;
  int         count      = 2;

  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, count, &testStore, NULL), -1);                  // not initialized
  testInit();
  COR_CHECK(corLdCoreItemById(1) == NULL);
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, 0, &testStore, NULL), -1);
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, 0x10001, &testStore, NULL), -1);
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, count, &testStore, &missing), -1);
  COR_CHECK(contextItemLookup(corLdCoreContext(), missing) != NULL);
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, count, &testStore, NULL), -1);

  CorLdCoreTerm termV[] = { { "bridge", NULL }, { NULL, NULL } };
  corLdCoreTermsAdd(termV, &testStore);

  CorHashTable* tableP = corLdCoreContext()->nameHT;
  for (int slot = 0; slot < tableP->arraySize; slot++)
  {
    for (CorHashListItem* listP = tableP->array[slot]; listP != NULL; listP = listP->next)
      nameV[count++] = ((CorLdItem*) listP->data)->name;
  }

  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, count, &testStore, &missing), 0);
  COR_CHECK(corLdCoreItemById(0) == NULL);
  COR_CHECK(corLdCoreItemById(1) == NULL);
  COR_CHECK(corLdCoreItemById(count) == NULL);
  for (int id = 2; id < count; id++)
  {
    COR_CHECK_STR(corLdCoreItemById(id)->name, nameV[id]);
    COR_CHECK_INT(corLdCoreItemById(id)->termId, id);

    CorLdItem* twinP = contextItemLookup(corLdCorePristine(), nameV[id]);
    COR_CHECK((twinP == NULL) ? (strcmp(nameV[id], "bridge") == 0) : (twinP->termId == id));
  }
}


static uintptr_t me(void)
{
  return 17;
}

static int slept = 0;

static void sleepMs(int ms)
{
  slept += ms;
}

COR_TEST(concurrency)
{
  COR_CHECK(corLdOwner() == (uintptr_t) pthread_self());
  corLdSleepMs(1);
  corLdConcurrencySet(me, sleepMs);
  corLdSleepMs(5);
  COR_CHECK_INT(corLdOwner(), 17);
  COR_CHECK_INT(slept, 5);
}


#if defined(__linux__)    // mocks
static int left = 0;                                                    // allocations until one fails

static char* allocUntil(CorAlloc* kaP, unsigned long long size)
{
  return (left-- > 0) ? __real_corAlloc(kaP, size) : NULL;
}

static void* noMalloc(size_t size)
{
  return NULL;
}

COR_TEST(outOfMemory)                                                   // at every allocation in turn: no core, or a whole one
{
  testWeb(MIRROR, "{'@context': [{'@vocab': '" VOCAB "', 'value': '" CORE "hasValue'}, {'object': '" CORE "hasObject'}]}");

  mallocMock = noMalloc;
  COR_CHECK_INT(corLdInit(&testStore, NULL, NULL, NULL), -1);
  mallocMock = NULL;

  for (int mirror = 0; mirror < 2; mirror++)
  {
    int blocks = 0;
    int r;

    do
    {
      left         = blocks;
      blocks      += (mirror == 1) ? 1 : 1 + blocks / 100;              // the embedded core takes thousands
      corAllocMock = allocUntil;
      r            = corLdInit(&testStore, (mirror == 1) ? MIRROR : NULL, testDownload, testError);
      corAllocMock = NULL;
      COR_CHECK((r == 0) || (corLdCoreContext() == NULL));
    } while ((r != 0) && (blocks < 10000));

    COR_CHECK_INT(r, 0);
    COR_CHECK(blocks > 50);
    COR_CHECK_STR(testExpand(NULL, CORE "hasObject"), "object");
    corLdCleanup();
  }
}


COR_TEST(outOfMemoryLater)
{
  CorLdCoreTerm termV[]  = { { "bridge", "@id" }, { NULL, NULL } };
  const char*   nameV[2] = { NULL, "value" };
  int           r;

  testInit();
  corAllocMock = allocUntil;
  left         = 0;
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, 2, &testStore, NULL), -1);

  for (int blocks = 0; blocks < 5; blocks++)
  {
    left = blocks;
    r    = corLdCoreTermsAdd(termV, &testStore);
    COR_CHECK_INT(r, -1);
    corHashItemRemove(corLdCoreContext()->nameHT, "bridge");            // the fifth: in one table, not the other
  }

  left = 5;
  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), 1);
}
#endif  // mocks
