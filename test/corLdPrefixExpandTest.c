//
// FILE            corLdPrefixExpandTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdPrefixExpand.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext


static const char* expand(CorLdContext* contextP, const char* name)
{
  return corLdPrefixExpand(contextP, name, &testArena);
}


COR_TEST(userPrefix)
{
  testInit();
  CorLdContext* contextP = testContext("{'ex': 'http://a.org/', 'no': null, 'kw': '@type', 'word': 'http://a.org/word'}");

  COR_CHECK_STR(expand(contextP, "ex:speed"), "http://a.org/speed");
  COR_CHECK_STR(expand(contextP, "ex:a:b/c"), "http://a.org/a:b/c");
  COR_CHECK_STR(expand(contextP, "ex:"), "http://a.org/");
  COR_CHECK_STR(expand(contextP, "ex:/x"), "http://a.org//x");
  COR_CHECK_STR(expand(contextP, "no:speed"), NULL);                    // decoupled
  COR_CHECK_STR(expand(contextP, "nn:speed"), NULL);                    // unknown
  COR_CHECK_STR(expand(contextP, "kw:speed"), NULL);                    // an alias of a keyword
}


COR_TEST(noPrefix)
{
  testInit();
  CorLdContext* contextP = testContext("{'http': 'http://a.org/', 'https': 'http://a.org/', 'urn': 'http://a.org/', 'ex': 'http://a.org/', "
                                       "'': 'http://a.org/', 'htt': 'http://b.org/'}");

  COR_CHECK_STR(expand(contextP, "http:x"), NULL);
  COR_CHECK_STR(expand(contextP, "https:x"), NULL);
  COR_CHECK_STR(expand(contextP, "urn:x"), NULL);
  COR_CHECK_STR(expand(contextP, "htt:x"), "http://b.org/x");
  COR_CHECK_STR(expand(contextP, "ex://x"), NULL);
  COR_CHECK_STR(expand(contextP, "://"), NULL);
  COR_CHECK_STR(expand(contextP, ":x"), NULL);
  COR_CHECK_STR(expand(contextP, "ex"), NULL);
  COR_CHECK_STR(expand(contextP, ""), NULL);
  COR_CHECK_STR(expand(contextP, NULL), NULL);
  COR_CHECK_STR(expand(NULL, "ex:x"), NULL);
}


COR_TEST(corePrefix)
{
  testInit();
  CorLdContext* contextV[] = { corLdCoreContext(), corLdCorePristine() };

  for (int ix = 0; ix < 2; ix++)
  {
    COR_CHECK_STR(expand(contextV[ix], "ngsi-ld:speed"), CORE "speed");
    COR_CHECK_STR(expand(contextV[ix], "geojson:Point"), "https://purl.org/geojson/vocab#Point");
    COR_CHECK_STR(expand(contextV[ix], "id:x"), NULL);                  // terms of the core, but no prefixes
    COR_CHECK_STR(expand(contextV[ix], "status:x"), NULL);
  }

  CorLdCoreTerm termV[] = { { "bridge", NULL }, { NULL, NULL } };
  corLdCoreTermsAdd(termV, &testStore);
  COR_CHECK_STR(expand(corLdCoreContext(), "bridge:x"), NULL);          // a core term without an IRI
}


COR_TEST(corePrefixIsNotRedefined)                                      // TS 104-175 § 8.2.4: the core has absolute precedence
{
  testInit();
  CorLdContext* contextP = testContext("{'ngsi-ld': 'http://a.org/', 'geojson': {'@id': 'http://b.org/'}, 'x': 'ngsi-ld:x'}");

  COR_CHECK_STR(testExpand(contextP, "ngsi-ld:speed"), CORE "speed");
  COR_CHECK_STR(testExpand(contextP, "geojson:speed"), "https://purl.org/geojson/vocab#speed");
  COR_CHECK_STR(testExpand(contextP, "x"), CORE "x");
}


COR_TEST(arraysOfContexts)                                              // the last one first - at any depth
{
  testInit();
  testWeb("http://a.org/compound", "{'@context': ['http://a.org/ex', {'ey': 'http://y.org/'}]}");
  testWeb("http://a.org/ex", "{'@context': {'ex': 'http://x.org/'}}");

  CorLdContext* contextP = testContext("[{'ex': 'http://1.org/', 'ez': 'http://1.org/'}, {'ex': 'http://2.org/'}]");
  COR_CHECK_STR(expand(contextP, "ex:a"), "http://2.org/a");
  COR_CHECK_STR(expand(contextP, "ez:a"), "http://1.org/a");

  contextP = testContext("['http://a.org/compound', '" CORLD_CORE_CONTEXT_URL "']");
  COR_CHECK_STR(expand(contextP, "ex:a"), "http://x.org/a");
  COR_CHECK_STR(expand(contextP, "ey:a"), "http://y.org/a");
  COR_CHECK_STR(expand(contextP, "ngsi-ld:a"), CORE "a");
}


COR_TEST(everyPrefixLength)                                             // around the size of the function's own buffer, and far past it
{
  testInit();

  for (int len = 1; len < 5000; len += (len < 300) ? 1 : 997)
  {
    char json[7000];
    char name[6000];

    memset(name, 'p', len);
    name[len] = 0;
    sprintf(json, "{'%s': 'http://a.org/'}", name);
    strcpy(&name[len], ":x");

    COR_CHECK_STR(expand(testContext(json), name), "http://a.org/x");
  }
}


#if defined(__linux__)    // mocks
static int left = 0;                                                    // allocations until corAlloc fails

static char* allocUntil(CorAlloc* kaP, unsigned long long size)
{
  return (left-- > 0) ? __real_corAlloc(kaP, size) : NULL;
}

COR_TEST(outOfMemory)
{
  char name[400];

  testInit();
  memset(name, 'p', sizeof(name));
  strcpy(&name[300], ":x");

  CorLdContext* contextP = testContext("{'ex': 'http://a.org/'}");

  corAllocMock = allocUntil;
  left = 0;
  COR_CHECK(expand(contextP, "ex:a") == NULL);
  left = 0;
  COR_CHECK(expand(contextP, name) == NULL);
}
#endif  // mocks
