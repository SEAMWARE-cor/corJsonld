//
// FILE            corLdCompactTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdCompact.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext


COR_TEST(theCoreContext)                                                // every term: its IRI to its name, and all its spellings to one name
{
  testInit();
  CorLdContext* contextV[] = { NULL, corLdCoreContext(), testContext("{'a': 'http://a.org/a'}"), testContext("[{}, '" CORLD_CORE_CONTEXT_URL "']") };
  CorHashTable* tableP     = corLdCorePristine()->nameHT;
  int           terms      = 0;

  for (int slot = 0; slot < tableP->arraySize; slot++)
  {
    for (CorHashListItem* listP = tableP->array[slot]; listP != NULL; listP = listP->next)
    {
      CorLdItem* itemP = listP->data;

      ++terms;
      COR_CHECK(corLdAlreadyExpanded(itemP->id) == true);
      COR_CHECK(corLdCoreItemByIri(itemP->id) == itemP);                // no other term has the same IRI

      for (int ix = 0; ix < 4; ix++)
      {
        const char* expanded = testExpand(contextV[ix], itemP->name);

        COR_CHECK_STR(testCompact(contextV[ix], itemP->id), itemP->name);
        COR_CHECK_STR(testCompact(contextV[ix], expanded), itemP->name);
        COR_CHECK_STR(testExpand(contextV[ix], itemP->id), itemP->name);
        COR_CHECK_STR(expanded, (itemP->id[0] == '@') ? itemP->id : itemP->name);
      }
    }
  }

  COR_CHECK(terms > 150);
}


//
// roundTrip - what iri is compacted to expands to iri again
//
static void roundTrip(CorLdContext* contextP, const char* iri, const char* expected)
{
  const char* compacted = testCompact(contextP, iri);

  COR_CHECK_STR(compacted, expected);
  COR_CHECK_STR(testExpand(contextP, compacted), iri);
}


COR_TEST(userTerms)
{
  testInit();
  CorLdContext* contextP = testContext("{'speed': 'http://a.org/speed', 'ex': 'http://x.org/', 'exa': 'http://x.org/a#'}");

  roundTrip(contextP, "http://a.org/speed", "speed");
  roundTrip(contextP, "http://a.org/other", "http://a.org/other");
  roundTrip(contextP, "http://x.org/b", "ex:b");
  roundTrip(contextP, "http://x.org/a#b", "exa:b");                     // the longest prefix
  roundTrip(contextP, "http://x.org/", "ex");
  roundTrip(contextP, "http://x.org//b", "ex:/b");
  roundTrip(contextP, "http://x.org///b", "http://x.org///b");          // "ex://b" is no compact IRI
  roundTrip(contextP, VOCAB "b", "b");
  COR_CHECK_STR(testCompact(contextP, "b"), "b");
  COR_CHECK_STR(testCompact(contextP, NULL), NULL);
  COR_CHECK_STR(testCompact(contextP, CORE "errors/BadRequestData"), CORE "errors/BadRequestData");
  COR_CHECK_STR(testCompact(contextP, "@value"), "@value");
}


COR_TEST(aNameOfTheCoreIsTheCores)                                      // TS 104-175 § 8.2.4: "absolute precedence", at compaction too
{
  testInit();
  CorLdContext* contextP = testContext("{'location': 'http://a.org/location', 'type': 'http://a.org/type', 'ex': 'http://a.org/'}");

  roundTrip(contextP, "http://a.org/location", "ex:location");
  roundTrip(contextP, "http://a.org/type", "ex:type");
  COR_CHECK_STR(testCompact(contextP, CORE "location"), "location");

  contextP = testContext("{'location': 'http://a.org/location', 'place': 'http://a.org/location'}");
  roundTrip(contextP, "http://a.org/location", "place");
}


COR_TEST(redefinedInALaterContext)
{
  testInit();
  testWeb("http://a.org/c1", "{'@context': {'a': 'http://1.org/a', 'b': 'http://1.org/b'}}");

  CorLdContext* contextP = testContext("['http://a.org/c1', {'a': 'http://2.org/a'}, {'b': null}, '" CORLD_CORE_CONTEXT_URL "']");
  roundTrip(contextP, "http://2.org/a", "a");
  roundTrip(contextP, "http://1.org/a", "http://1.org/a");
  roundTrip(contextP, "http://1.org/b", "http://1.org/b");

  contextP = testContext("[['http://a.org/c1', {'c': 'http://1.org/c'}], [{'a': 'http://2.org/a'}]]");
  roundTrip(contextP, "http://1.org/a", "http://1.org/a");
  roundTrip(contextP, "http://1.org/b", "b");
  roundTrip(contextP, "http://1.org/c", "c");
}


COR_TEST(vocabNamesThatMeanSomethingElse)                               // JSON-LD 1.1 API § 5.6.2, step 4
{
  testInit();
  CorLdContext* contextP = testContext("{'speed': 'http://a.org/speed', 'no': null, 'ex': 'http://x.org/', 'same': '" VOCAB "same'}");

  roundTrip(contextP, VOCAB "speed", "ngsi-ld:default-context/speed");
  roundTrip(contextP, VOCAB "no", "ngsi-ld:default-context/no");        // "no" is decoupled: the member would be dropped
  roundTrip(contextP, VOCAB "same", "same");
  roundTrip(contextP, VOCAB "location", "ngsi-ld:default-context/location");
  roundTrip(NULL, VOCAB "location", "ngsi-ld:default-context/location");
  roundTrip(contextP, VOCAB "ex:a", "ngsi-ld:default-context/ex:a");    // "ex:a" is http://x.org/a
  roundTrip(contextP, VOCAB "ngsi-ld:a", "ngsi-ld:default-context/ngsi-ld:a");
  roundTrip(contextP, VOCAB "ey:a", "ey:a");
  roundTrip(contextP, VOCAB "@id", "ngsi-ld:default-context/@id");
  roundTrip(contextP, VOCAB "http://b.org/", "ngsi-ld:default-context/http://b.org/");
  roundTrip(contextP, VOCAB, VOCAB);                                    // never the empty name

  contextP = testContext("{'speed': 'http://a.org/speed', 'dc': '" VOCAB "'}");
  roundTrip(contextP, VOCAB "speed", "dc:speed");                       // a longer prefix than the core's
}


COR_TEST(prefixesThatWouldNotExpandBack)
{
  testInit();
  roundTrip(testContext("[{'ex': 'http://1.org/'}, {'ex': 'http://2.org/'}]"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("[{'ex': 'http://1.org/', 'e1': 'http://1.org/'}, {'ex': 'http://2.org/'}]"), "http://1.org/a", "e1:a");
  roundTrip(testContext("{'ngsi-ld': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'urn': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'http': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'https': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'a:b': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'': 'http://1.org/'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'ex': 'http://1.org/', 'ex:a': 'http://2.org/a'}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("{'ex': 'http://1.org/', 'ex:a': null}"), "http://1.org/a", "http://1.org/a");
  roundTrip(testContext("[{'ex': 'http://1.org/', 'n': null, 'word': 'http://1.org'}, {}]"), "http://1.org/a", "ex:a");
}


COR_TEST(prefixOfEveryEnd)
{
  testInit();
  roundTrip(testContext("{'ex': 'urn:ex:'}"), "urn:ex:a", "ex:a");
  roundTrip(testContext("{'ex': 'http://x.org#'}"), "http://x.org#a", "ex:a");
  roundTrip(testContext("{'ex': 'http://x.org/x'}"), "http://x.org/xa", "http://x.org/xa");
}


COR_TEST(otherVersionsOfTheCore)                                        // ignored
{
  testInit();
  CorLdContext* contextP = testContext("[{'ex': 'http://1.org/'}, 'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld']");

  roundTrip(contextP, "http://1.org/a", "ex:a");
  roundTrip(contextP->contextV[1], "http://1.org/a", "http://1.org/a");
}


COR_TEST(everyPairOfContexts)                                           // expansion and compaction are each other's inverse, whatever the contexts
{
  const char* contextV[] =
  {
    "{}",
    "{'a': 'http://1.org/a', 'b': 'http://1.org/b', 'ex': 'http://1.org/'}",
    "{'a': 'http://2.org/a', 'b': null, 'ex': 'http://2.org/', 'location': 'http://2.org/location'}",
    "{'a': 'b', 'b': 'http://1.org/a', 'ex': 'urn:ex:', 'ex:a': {'@type': '@id'}, 'type': 'http://2.org/type'}",
    "{'c': '" VOCAB "a', 'a': 'ngsi-ld:a', 'value': '" VOCAB "value', 'ngsi-ld': 'http://1.org/'}",
    "{'c': {'@id': 'ex:c'}, 'ex': '" VOCAB "', 'x': 'ex', 'geojson': 'http://1.org/'}",
    "null"
  };
  const char* baseV[] = { "http://1.org/", "http://2.org/", "urn:ex:", VOCAB, CORE, "http://3.org/" };
  const char* nameV[] = { "a", "b", "c", "x", "ex", "ex:a", "ex:c", "location", "type", "no" };
  int         bad     = 0;

  testInit();
  for (int ix = 0; ix < 49; ix++)
  {
    char json[1024];

    snprintf(json, sizeof(json), "[%s, %s]", contextV[ix / 7], contextV[ix % 7]);
    CorLdContext* contextP = testContext(json);

    for (int jx = 0; jx < 60; jx++)
    {
      char iri[256];

      snprintf(iri, sizeof(iri), "%s%s", baseV[jx / 10], nameV[jx % 10]);

      const char* stored    = testExpand(contextP, iri);                // a core term's IRI is its short name
      const char* compacted = testCompact(contextP, iri);

      if (strcmp(testExpand(contextP, compacted), stored) != 0)
      {
        ++bad;
        printf("%s: %s is compacted to %s, and that expands to %s\n", json, iri, compacted, testExpand(contextP, compacted));
      }
    }
  }

  COR_CHECK_INT(bad, 0);
}


COR_TEST(notInitialized)
{
  COR_CHECK_STR(testCompact(NULL, VOCAB "a"), VOCAB "a");
}


#if defined(__linux__)    // mocks
static char* noMemory(CorAlloc* kaP, unsigned long long size)
{
  return NULL;
}

COR_TEST(outOfMemory)
{
  testInit();
  CorLdContext* contextP = testContext("{'ex': 'http://x.org/'}");

  corAllocMock = noMemory;
  COR_CHECK_STR(testCompact(contextP, "http://x.org/a"), "http://x.org/a");
}
#endif  // mocks
