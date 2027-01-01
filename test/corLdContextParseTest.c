//
// FILE            corLdContextParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdContextParse.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext


static CorLdItem* term(CorLdContext* contextP, const char* name)
{
  static CorLdItem none = { "none", "none", "none" };
  CorLdItem*       itemP = contextItemLookup(contextP, name);

  return (itemP != NULL) ? itemP : &none;
}


COR_TEST(simpleTerms)
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://a.org/a', 'b': 'urn:x:b', 'c': 'did:web:c', 'd': 'ftp://a.org/d', 'e': 'https://a.org/e'}");

  COR_CHECK_STR(term(contextP, "a")->id, "http://a.org/a");
  COR_CHECK_STR(term(contextP, "b")->id, "urn:x:b");
  COR_CHECK_STR(term(contextP, "c")->id, "did:web:c");                  // no such prefix: an IRI of some other scheme
  COR_CHECK_STR(term(contextP, "d")->id, "ftp://a.org/d");
  COR_CHECK_STR(term(contextP, "e")->id, "https://a.org/e");
  COR_CHECK_STR(term(contextP, "a")->type, NULL);
  COR_CHECK_INT(term(contextP, "a")->container, CorLdContainerNone);
  COR_CHECK_STR(contextP->url, NULL);
  COR_CHECK_STR(contextP->id, NULL);
  COR_CHECK_INT(testErrors, 0);
}


COR_TEST(expandedDefinitions)
{
  testInit();
  CorLdContext* contextP = testContext("{'a': {'@id': 'http://a.org/a', '@type': '@id'}, 'b': {'@id': 'http://a.org/b', '@type': null},"
                                       " 'c': {'@id': null, '@type': '@vocab'}, 'd': {'@id': 'http://a.org/d', '@container': 7}}");

  COR_CHECK_STR(term(contextP, "a")->id, "http://a.org/a");
  COR_CHECK_STR(term(contextP, "a")->type, "@id");
  COR_CHECK_STR(term(contextP, "b")->type, NULL);
  COR_CHECK_STR(term(contextP, "c")->id, NULL);
  COR_CHECK_STR(term(contextP, "c")->type, "@vocab");
  COR_CHECK_INT(term(contextP, "d")->container, CorLdContainerNone);
}


COR_TEST(containers)
{
  struct { const char* name; CorLdContainer container; } caseV[] =
  {
    { "@language", CorLdContainerLanguage }, { "@index", CorLdContainerIndex }, { "@list", CorLdContainerList }, { "@set",  CorLdContainerSet },
    { "@type",     CorLdContainerType },     { "@id",    CorLdContainerId },    { "@graph", CorLdContainerGraph }, { "@nest", CorLdContainerOther }
  };

  testInit();
  for (int ix = 0; ix < 8; ix++)
  {
    char json[128];

    snprintf(json, sizeof(json), "{'a': {'@id': 'http://a.org/a', '@container': '%s'}}", caseV[ix].name);
    COR_CHECK_INT(term(testContext(json), "a")->container, caseV[ix].container);
  }
}


COR_TEST(settingsAreNoTerms)
{
  testInit();
  CorLdContext* contextP = testContext("{'@version': 1.1, '@base': null, '@language': 'en', '@protected': true, '@madeUp': 'http://a.org/x',"
                                       " '@vocab': 'http://a.org/v#', 'a': 'http://a.org/a'}");

  COR_CHECK_STR(term(contextP, "@version")->name, "none");
  COR_CHECK_STR(term(contextP, "@madeUp")->name, "none");
  COR_CHECK_STR(term(contextP, "a")->id, "http://a.org/a");
  COR_CHECK_STR(contextP->vocab, "http://a.org/v#");
  COR_CHECK_STR(testContext("{'@vocab': null}")->vocab, NULL);
}


COR_TEST(invalidContexts)
{
  struct { const char* json; int status; const char* title; const char* detail; } caseV[] =
  {
    { "{'a': 5}",                          400, "Invalid @context",           "'a'" },
    { "{'a': true}",                       400, "Invalid @context",           "'a'" },
    { "{'a': []}",                         400, "Invalid @context",           "'a'" },
    { "{'a': {'@id': 5}}",                 400, "Invalid @context",           "@id must be" },
    { "{'a': {'@id': {}}}",                400, "Invalid @context",           "@id must be" },
    { "{'a': {'@id': 'x:y', '@type': 5}}", 400, "Invalid @context",           "@type must be" },
    { "{'@vocab': 5}",                     400, "Invalid @context",           "@vocab must be" },
    { "{'@import': 'http://a.org/c'}",     501, "Not Implemented",            "@import" },
    { "{'a': {'@id': 'x:y', '@context': {'b': 'http://a.org/b'}}}", 400, "Scoped Context Not Allowed", "'a'" },
    { "{'a': 'a:x'}",                      400, "Invalid @context",           "refers to itself" },
    { "{'a': 'b', 'b': 'a'}",              400, "Invalid @context",           "refers to itself" },
    { "{'a': 'b:x', 'b': 'c:x', 'c': 'a:x'}", 400, "Invalid @context",        "refers to itself" },
    { "{'a': 'b', 'b': null}",             400, "Invalid @context",           "defined as null" },
    { "[{'b': null}, {'a': 'b'}]",         400, "Invalid @context",           "defined as null" },
    { "5",                                 400, "Invalid @context",           "an @context must be" },
    { "true",                              400, "Invalid @context",           "an @context must be" },
    { "['http://a.org/ok', 5]",            400, "Invalid @context",           "an @context must be" },
    { "[{'a': 5}]",                        400, "Invalid @context",           "'a'" },
  };

  testInit();
  testWeb("http://a.org/ok", "{'@context': {}}");

  for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix++)
  {
    testErrors = 0;
    COR_CHECK(testContext(caseV[ix].json) == NULL);
    COR_CHECK_INT(testErrors, 1);
    COR_CHECK_INT(testErrorStatus, caseV[ix].status);
    COR_CHECK_STR(testErrorTitle, caseV[ix].title);
    COR_CHECK(strstr(testErrorDetail, caseV[ix].detail) != NULL);
  }

  COR_CHECK(corLdContextFromTree(NULL, &testArena, NULL) == NULL);
}


COR_TEST(nobodyToReportTo)                                              // no error function
{
  corLdInit(&testStore, NULL, NULL, NULL);
  COR_CHECK(testContext("{'a': 5}") == NULL);
  COR_CHECK(testContext("{'@import': 'http://a.org/c'}") == NULL);
  COR_CHECK(testContext("{'a': {'@context': {}}}") == NULL);
}


COR_TEST(longNamesInErrors)
{
  char json[3000];

  testInit();
  memset(json, 'x', sizeof(json));
  json[0] = '{';
  json[1] = '\'';
  strcpy(&json[2500], "': 5}");
  COR_CHECK(testContext(json) == NULL);
  COR_CHECK_INT(strlen(testErrorDetail), 511);
}


COR_TEST(prefixesInAnyOrder)                                            // a prefix may be defined after its use, and by another prefix
{
  testInit();

  for (int ix = 0; ix < 60; ix++)                                       // the names decide the order in the hash table
  {
    char json[256];
    char nameV[3][16];

    for (int jx = 0; jx < 3; jx++)
      snprintf(nameV[jx], sizeof(nameV[jx]), "%c%d", "abc"[jx], ix * (jx + 1));

    snprintf(json, sizeof(json), "{'%s': '%s:x/', '%s': '%s:y/', '%s': 'http://c.org/', 'ex:t': {'@type': '@id'}, 'ex': '%s:z/'}",
             nameV[0], nameV[1], nameV[1], nameV[2], nameV[2], nameV[0]);

    CorLdContext* contextP = testContext(json);
    COR_CHECK_STR(term(contextP, nameV[0])->id, "http://c.org/y/x/");
    COR_CHECK_STR(term(contextP, nameV[1])->id, "http://c.org/y/");
    COR_CHECK_STR(term(contextP, "ex:t")->id, "http://c.org/y/x/z/t");
    COR_CHECK_STR(testCompact(contextP, "http://c.org/y/x/"), nameV[0]);
  }
}


COR_TEST(idsThatAreTerms)                                               // JSON-LD 1.1 API § 5.2.2 (vocab: true): a term's IRI, or the @vocab's
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'b', 'b': {'@id': 'c'}, 'c': 'http://c.org/c', 'place': 'location', 'word': 'word2', 'key': '@type',"
                                       " 'typed': {'@type': '@id'}, 'same': 'same', 'k2': 'key', 'colon': ':x', 'no': '@madeUp', 'dot': 'no'}");

  COR_CHECK_STR(term(contextP, "a")->id, "http://c.org/c");
  COR_CHECK_STR(term(contextP, "b")->id, "http://c.org/c");
  COR_CHECK_STR(term(contextP, "place")->id, CORE "location");
  COR_CHECK_STR(term(contextP, "word")->id, VOCAB "word2");
  COR_CHECK_STR(term(contextP, "key")->id, "@type");
  COR_CHECK_STR(term(contextP, "k2")->id, "@type");
  COR_CHECK_STR(term(contextP, "typed")->id, VOCAB "typed");
  COR_CHECK_STR(term(contextP, "typed")->type, "@id");
  COR_CHECK_STR(term(contextP, "same")->id, VOCAB "same");
  COR_CHECK_STR(term(contextP, "colon")->id, VOCAB ":x");
  COR_CHECK_STR(term(contextP, "no")->id, VOCAB "no");                  // like a keyword, but none: no definition (§ 4.2.2, 14.2.2)
  COR_CHECK_STR(testExpand(contextP, "typed"), VOCAB "typed");
}


COR_TEST(prefixesOfAliasesOfKeywords)
{
  testInit();
  CorLdContext* contextP = testContext("{'kw': '@type', 'a': 'kw:x', 'no': null, 'b': 'no:x'}");

  COR_CHECK_STR(term(contextP, "a")->id, "kw:x");
  COR_CHECK_STR(term(contextP, "b")->id, "no:x");
}


COR_TEST(theContextsBeforeInTheArray)                                   // JSON-LD 1.1 API § 4.1.2: processed in order, each on top of those before
{
  testInit();
  testWeb("http://a.org/ex", "{'@context': {'ex': 'http://x.org/', 'b': 'http://x.org/b'}}");
  testWeb("http://a.org/two", "{'@context': ['ex', {'a': 'ex:a', 'c': 'b'}]}");

  const char* jsonV[] =
  {
    "[{'ex': 'http://x.org/', 'b': 'http://x.org/b'}, {'a': 'ex:a', 'c': 'b'}]",
    "[{'ex': 'http://no.org/'}, {'ex': 'http://x.org/', 'b': 'http://x.org/b'}, [{'z': 'ex:z'}, {'a': 'ex:a', 'c': 'b'}]]",
    "['http://a.org/ex', {'a': 'ex:a', 'c': 'b'}]",
    "'http://a.org/two'"
  };

  for (int ix = 0; ix < 4; ix++)
  {
    CorLdContext* contextP = testContext(jsonV[ix]);

    COR_CHECK_STR(testExpand(contextP, "a"), "http://x.org/a");
    COR_CHECK_STR(testExpand(contextP, "c"), "http://x.org/b");
  }

  COR_CHECK_STR(testExpand(testContext("[{'ex': 'http://x.org/'}, null, {'a': 'ex:a'}]"), "a"), "ex:a");       // cleared
  COR_CHECK_STR(testExpand(testContext("[{'ex': 'http://x.org/'}, [null, {'a': 'ex:a'}]]"), "a"), "ex:a");
  COR_CHECK_STR(testExpand(testContext("[{'a': 'ex:a'}, {'ex': 'http://x.org/'}]"), "a"), "ex:a");             // not those after
}


COR_TEST(coreContextInTheArray)                                         // a definition that refers to the core's terms and prefixes: the same
{                                                                       // IRIs wherever the core context is in the array, or if it is not
  testInit();
  const char* core = "'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.9.jsonld'";
  const char* defs = "{'a': 'Property', 'b': 'ngsi-ld:speed', 'c': 'value', 'd': {'@id': 'geojson:Point'}, 'e': 'status:x'}";
  const char* fmtV[] = { NULL, "[%2$s, %1$s]", "[%1$s, %2$s]", "[[%2$s], %1$s]", "[%2$s, [%1$s]]" };
  char        json[512];

  for (int ix = 0; ix < 5; ix++)
  {
    if (ix == 0)
      snprintf(json, sizeof(json), "%s", defs);
    else
      snprintf(json, sizeof(json), fmtV[ix], defs, core);

    CorLdContext* contextP = testContext(json);

    COR_CHECK_STR(testExpand(contextP, "a"), CORE "Property");
    COR_CHECK_STR(testExpand(contextP, "b"), CORE "speed");
    COR_CHECK_STR(testExpand(contextP, "c"), CORE "hasValue");
    COR_CHECK_STR(testExpand(contextP, "d"), "https://purl.org/geojson/vocab#Point");
    COR_CHECK_STR(testExpand(contextP, "e"), "status:x");                // "status" is a core term, but no prefix
  }
}


COR_TEST(nullInAnArrayClears)
{
  testInit();
  CorLdContext* contextP = testContext("[{'a': 'http://a.org/a', 'b': 'http://a.org/b'}, null, {'b': 'http://b.org/b'}]");

  COR_CHECK_INT(contextP->contexts, 1);
  COR_CHECK_STR(testExpand(contextP, "a"), VOCAB "a");
  COR_CHECK_STR(testExpand(contextP, "b"), "http://b.org/b");
}


COR_TEST(emptyContexts)
{
  testInit();
  const char* jsonV[] = { "{}", "[]", "null", "[null]", "[[], [[]]]" };

  for (int ix = 0; ix < 5; ix++)
  {
    CorLdContext* contextP = testContext(jsonV[ix]);

    COR_CHECK(contextP != NULL);
    COR_CHECK_STR(testExpand(contextP, "a"), VOCAB "a");
    COR_CHECK_STR(testCompact(contextP, VOCAB "a"), "a");
  }
  COR_CHECK_INT(testErrors, 0);
}


COR_TEST(theSameNameTwice)                                              // the last one
{
  testInit();
  CorLdContext* contextP = testContext("{'a': {'@id': 'http://a.org/1', '@type': '@id', '@container': '@list'}, 'a': 'http://a.org/2'}");

  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/2");
  COR_CHECK_STR(term(contextP, "a")->type, NULL);
  COR_CHECK_INT(term(contextP, "a")->container, CorLdContainerNone);
  COR_CHECK_STR(testCompact(contextP, "http://a.org/2"), "a");
  COR_CHECK_STR(testCompact(contextP, "http://a.org/1"), "http://a.org/1");
}


COR_TEST(membersWithoutName)                                            // a tree made by hand
{
  CorNode member = { NULL };
  CorNode object = { NULL };

  testInit();
  member.type       = CorString;
  member.value.s    = "x";
  object.type       = CorObject;
  object.value.head = &member;
  COR_CHECK(corLdContextFromObject(&object, &testArena, NULL) != NULL);
}


COR_TEST(withUrl)
{
  testInit();
  CorNode*      treeP    = testTree("{'proof': {'@id': 'http://a.org/p', '@context': {}}, 'a': 'http://a.org/a'}");
  CorLdContext* contextP = corLdContextFromObject(treeP, &testArena, CORLD_CORE_CONTEXT_URL);    // the core may have scoped contexts

  COR_CHECK_STR(contextP->url, CORLD_CORE_CONTEXT_URL);
  COR_CHECK_STR(contextP->id, CORLD_CORE_CONTEXT_URL);
  COR_CHECK_STR(term(contextP, "proof")->id, "http://a.org/p");
  COR_CHECK(corLdContextFromObject(treeP, &testArena, "http://a.org/c") == NULL);
  COR_CHECK_STR(testErrorTitle, "Scoped Context Not Allowed");
}


COR_TEST(relativeReferences)
{
  testInit();
  testWeb("http://a.org/x/two", "{'@context': {'a': 'http://a.org/a'}}");

  CorLdContext* contextP = corLdContextFromTree(corTreeLookup(testTree("{'@context': ['two']}"), "@context"), &testArena, "http://a.org/x/one");
  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
}


COR_TEST(nestedDeep)                                                    // the JSON parser's limit is 100
{
  char json[400];
  int  len = 0;

  testInit();
  for (int ix = 0; ix < 95; ix++)
    json[len++] = '[';
  len += sprintf(&json[len], "{'a': 'http://a.org/a', 'ex': 'http://x.org/'}");
  for (int ix = 0; ix < 95; ix++)
    json[len++] = ']';
  json[len] = 0;

  CorLdContext* contextP = testContext(json);
  COR_CHECK_STR(testExpand(contextP, "a"), "http://a.org/a");
  COR_CHECK_STR(testExpand(contextP, "ex:b"), "http://x.org/b");
  COR_CHECK_STR(testCompact(contextP, "http://a.org/a"), "a");
}


COR_TEST(definitionsThatReferFar)                                       // a chain of 30 is fine, thousands are refused - and end
{
  testInit();

  for (int count = 30; count <= 3000; count += 2970)
  {
    char* json = malloc(count * 32 + 64);
    int   len  = sprintf(json, "{'t0': 'http://a.org/'");

    for (int ix = 1; ix < count; ix++)
      len += sprintf(&json[len], ",'t%d': 't%d:x/'", ix, ix - 1);
    strcpy(&json[len], "}");

    CorLdContext* contextP = testContext(json);
    if (count == 30)
      COR_CHECK_INT(strlen(term(contextP, "t29")->id), 13 + 29 * 2);
    else if (contextP == NULL)                                          // which term is first is up to the hash: if refused, with the error
      COR_CHECK(strstr(testErrorDetail, "refers to itself") != NULL);
    free(json);
  }
}


COR_TEST(manyTermsAndEnormousNames)
{
  char* json  = malloc(400000);
  char* name  = malloc(100001);
  int   len   = sprintf(json, "{'t0': 'http://a.org/t0'");

  testInit();
  for (int ix = 1; ix < 2000; ix++)
    len += sprintf(&json[len], ",'t%d': 'http://a.org/t%d'", ix, ix);
  memset(name, 'n', 100000);
  name[100000] = 0;
  sprintf(&json[len], ",'%s': 'http://a.org/%s'}", name, name);

  CorLdContext* contextP = testContext(json);
  COR_CHECK_STR(testExpand(contextP, "t1999"), "http://a.org/t1999");
  COR_CHECK_STR(testCompact(contextP, "http://a.org/t1234"), "t1234");
  COR_CHECK_STR(testCompact(contextP, testExpand(contextP, name)), name);
  free(json);
  free(name);
}


COR_TEST(iriHash)
{
  char iri[64] = "https://uri.etsi.org/ngsi-ld/default-context/temperature";

  for (int len = strlen(iri); len >= 0; len--)                          // every length, in a block of exactly that size
  {
    char* copy = malloc(len + 1);

    memcpy(copy, iri, len);
    copy[len] = 0;
    COR_CHECK(corLdIriHash(copy) == corLdIriHash(memcpy(corAlloc(&testArena, len + 1), copy, len + 1)));
    if (len > 0)
    {
      unsigned int code = corLdIriHash(copy);

      copy[len - 1] ^= 1;
      COR_CHECK(corLdIriHash(copy) != code);
    }
    free(copy);
  }
}


static const char* document = "{'@context': [{'@vocab': 'http://v.org/', 'ex': 'http://x.org/', 'a': {'@id': 'ex:a', '@type': '@id', '@container': '@set'},"
                              " 'n': null, 'w': 'word', 'l': 'a'}, [{'b': 'ex:b'}], null, {'c': 'http://c.org/c'}]}";

COR_TEST(damagedDocuments)                                              // every truncation, every byte replaced: a context or none, no crash
{
  testInit();
  int len = strlen(document);

  for (int cut = 0; cut < len; cut++)
  {
    CorLdContext* contextP = NULL;
    CorAlloc      ka;
    CorJson       corJson;
    char          buf[64];
    char*         copy = malloc(cut + 1);

    memcpy(copy, testQuotes(document), cut);
    copy[cut] = 0;
    corAllocBufferInit(&ka, buf, sizeof(buf), 8192, NULL, "test");

    CorNode* treeP = corJsonParse(corJsonCreate(&corJson, &ka), copy);
    if ((treeP != NULL) && (corTreeLookup(treeP, "@context") != NULL))
      contextP = corLdContextFromTree(corTreeLookup(treeP, "@context"), &ka, NULL);
    COR_CHECK((contextP == NULL) || (cut == len - 1));
    corAllocBufferReset(&ka, false);
    free(copy);
  }

  for (int ix = 0; ix < len; ix++)
  {
    for (int c = 1; c < 256; c += (ix % 7) + 1)
    {
      CorAlloc ka;
      CorJson  corJson;
      char     buf[64];
      char*    copy = malloc(len + 1);

      memcpy(copy, testQuotes(document), len + 1);
      copy[ix] = c;
      corAllocBufferInit(&ka, buf, sizeof(buf), 8192, NULL, "test");

      CorNode* treeP = corJsonParse(corJsonCreate(&corJson, &ka), copy);
      if ((treeP != NULL) && (corTreeLookup(treeP, "@context") != NULL))
      {
        CorLdContext* contextP = corLdContextFromTree(corTreeLookup(treeP, "@context"), &ka, NULL);

        if (contextP != NULL)
          COR_CHECK(corLdExpand(contextP, "c", &ka, NULL, NULL) != NULL);
      }
      corAllocBufferReset(&ka, false);
      corAllocBufferReset(&testArena, true);
      free(copy);
    }
  }
}


#if defined(__linux__)    // mocks
static int left = 0;                                                    // allocations until corAlloc fails

static char* allocUntil(CorAlloc* kaP, unsigned long long size)
{
  return (left-- > 0) ? __real_corAlloc(kaP, size) : NULL;
}

COR_TEST(outOfMemory)                                                   // at every allocation in turn: no context rather than half of one
{
  testInit();
  CorNode*    treeP  = corTreeLookup(testTree(document), "@context");
  CorNode*    nullP  = corTreeLookup(testTree("{'@context': null}"), "@context");
  const char* urlV[] = { NULL, "http://a.org/c" };

  for (int ix = 0; ix < 3; ix++)
  {
    CorLdContext* contextP;
    int           blocks = 0;

    do
    {
      left         = blocks++;
      corAllocMock = allocUntil;
      if (ix < 2)
        contextP = corLdContextFromObject(treeP->value.head, &testArena, urlV[ix]);
      else
        contextP = corLdContextFromTree(treeP, &testArena, NULL);
      corAllocMock = NULL;
    } while ((contextP == NULL) && (blocks < 200));

    COR_CHECK(blocks > 20);
    COR_CHECK(contextP != NULL);
    if (ix < 2)
      COR_CHECK_STR(testExpand(contextP, "l"), "http://x.org/a");
    else
      COR_CHECK_STR(testExpand(contextP, "c"), "http://c.org/c");
  }

  left         = 0;
  corAllocMock = allocUntil;
  COR_CHECK(corLdContextFromTree(nullP, &testArena, NULL) == NULL);
  COR_CHECK_INT(testErrors, 0);
}
#endif  // mocks
