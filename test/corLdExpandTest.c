//
// FILE            corLdExpandTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdExpand.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext


static CorLdItem* itemP;                                                // what the last expand() gave besides the name
static bool       core;

static const char* expand(CorLdContext* contextP, const char* name)
{
  return corLdExpand(contextP, name, &testArena, &itemP, &core);
}


COR_TEST(coreTerms)                                                     // short, in every spelling
{
  testInit();
  const char* nameV[] = { "observedAt", CORE "observedAt", "ngsi-ld:observedAt" };

  for (int ix = 0; ix < 3; ix++)
  {
    COR_CHECK_STR(expand(NULL, nameV[ix]), "observedAt");
    COR_CHECK(core == true);
    COR_CHECK_STR(itemP->type, "DateTime");
    COR_CHECK_INT(itemP->flags, KJF_CORE_TERM | KJF_ATTR_TERM);
  }

  COR_CHECK_STR(expand(NULL, "type"), "@type");
  COR_CHECK_STR(expand(NULL, "@type"), "type");                         // the core's term for the keyword
  COR_CHECK_STR(expand(NULL, "@value"), "@value");
  COR_CHECK(itemP == NULL);
}


COR_TEST(userTerms)
{
  testInit();
  CorLdContext* contextP = testContext("{'speed': 'http://a.org/speed', 'ex': 'http://x.org/', 'no': null, 'kw': '@type', '@vocab': 'http://v.org/'}");

  COR_CHECK_STR(expand(contextP, "speed"), "http://a.org/speed");
  COR_CHECK_STR(itemP->name, "speed");
  COR_CHECK(core == false);
  COR_CHECK_STR(expand(contextP, "ex:a"), "http://x.org/a");
  COR_CHECK(itemP == NULL);
  COR_CHECK_STR(expand(contextP, "no"), "no");                          // decoupled: as it is, with an item that has no IRI
  COR_CHECK_STR(itemP->id, NULL);
  COR_CHECK_STR(expand(contextP, "other"), VOCAB "other");              // the core's @vocab, not the user's
  COR_CHECK(itemP == NULL);
  COR_CHECK_STR(expand(contextP, "ngsi-ld:other"), CORE "other");
  COR_CHECK(core == true);
}


COR_TEST(theCoreIsNotRedefined)
{
  testInit();
  CorLdContext* contextP = testContext("{'type': 'http://a.org/type', 'location': 'http://a.org/location', 'value': null}");

  COR_CHECK_STR(expand(contextP, "type"), "@type");
  COR_CHECK_STR(expand(contextP, "location"), "location");
  COR_CHECK(core == true);
  COR_CHECK_STR(expand(contextP, "value"), "value");
  COR_CHECK(core == true);
}


COR_TEST(termsWithAColon)                                               // JSON-LD 1.1 API § 5.2.2, step 4: a term before a compact IRI
{
  testInit();
  CorLdContext* contextP = testContext("{'ex': 'http://x.org/', 'ex:age': {'@type': 'xsd:integer'}, 'ex:no': null, 'ex:at': {'@id': 'ngsi-ld:observedAt'}}");

  COR_CHECK_STR(expand(contextP, "ex:age"), "http://x.org/age");
  COR_CHECK_STR((itemP != NULL) ? itemP->type : "no item", "xsd:integer");
  COR_CHECK_STR(expand(contextP, "ex:no"), "ex:no");
  COR_CHECK((itemP != NULL) && (itemP->id == NULL));
  COR_CHECK_STR(expand(contextP, "ex:at"), "observedAt");
  COR_CHECK(core == true);
}


COR_TEST(namesThatLookLikeIris)
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://x.org/', '': 'http://empty.org/'}");
  const char*   caseV[]  =
  {
    "a:b",       "http://x.org/b",
    "a:",        "http://x.org/",
    "a:b:c",     "http://x.org/b:c",
    ":a",        VOCAB ":a",
    ":",         VOCAB ":",
    "://",       VOCAB "://",
    "a://b",     VOCAB "a://b",
    "b:a",       VOCAB "b:a",
    "id:x",      VOCAB "id:x",
    "status:x",  VOCAB "status:x",
    "http:x",    VOCAB "http:x",
    "http:/x",   VOCAB "http:/x",
    "http://",   "http://",
    "https://x", "https://x",
    "urn:",      "urn:",
    "urnx",      VOCAB "urnx",
    "",          "http://empty.org/",
  };

  for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix += 2)
    COR_CHECK_STR(expand(contextP, caseV[ix]), caseV[ix + 1]);

  COR_CHECK_STR(expand(NULL, ""), VOCAB);
  COR_CHECK(expand(contextP, NULL) == NULL);
}


COR_TEST(enormousName)
{
  testInit();
  char* name = malloc(1000001);

  memset(name, 'x', 1000000);
  name[1000000] = 0;
  COR_CHECK_INT(strlen(expand(NULL, name)), 1000000 + sizeof(VOCAB) - 1);
  name[500000] = ':';
  COR_CHECK_INT(strlen(expand(NULL, name)), 1000000 + sizeof(VOCAB) - 1);
  free(name);
}


COR_TEST(arraysOfContexts)
{
  testInit();
  CorLdContext* contextP = testContext("[{'a': 'http://1.org/a', 'b': 'http://1.org/b', 'c': 'http://1.org/c'}, [{'a': 'http://2.org/a'}, {'c': null}],"
                                       " 'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld']");

  COR_CHECK_STR(expand(contextP, "a"), "http://2.org/a");
  COR_CHECK_STR(expand(contextP, "b"), "http://1.org/b");
  COR_CHECK_STR(expand(contextP, "c"), "c");
}


static bool noDollar(const char* name)
{
  return strchr(name, '$') == NULL;
}

COR_TEST(nameCheck)                                                     // for the names that get the @vocab, and not inside values
{
  testInit();
  CorLdContext* contextP = testContext("{'a$': 'http://a.org/a'}");

  corLdSetVocabExpandCheck(noDollar);
  COR_CHECK_STR(expand(contextP, "b"), VOCAB "b");
  COR_CHECK_STR(expand(contextP, "b$"), NULL);
  COR_CHECK_STR(expand(contextP, "a$"), "http://a.org/a");
  COR_CHECK_STR(corLdExpandValueKey(contextP, "b$", &testArena, NULL, NULL), VOCAB "b$");
}


COR_TEST(vocab)
{
  testInit();
  testWeb("http://a.org/c", "{'@context': {'@vocab': 'http://v.org/'}}");

  COR_CHECK_STR(contextVocab(NULL), NULL);
  COR_CHECK_STR(contextVocab(corLdCoreContext()), VOCAB);
  COR_CHECK_STR(contextVocab(testContext("{'a': 'x:y'}")), NULL);
  COR_CHECK_STR(contextVocab(testContext("['http://a.org/c', {'@vocab': 'http://w.org/'}, {}]")), "http://w.org/");
  COR_CHECK_STR(contextVocab(testContext("['http://a.org/c', 'https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.6.jsonld']")), "http://v.org/");
}


COR_TEST(keywords)                                                      // JSON-LD 1.1 § 1.7
{
  const char* yesV[] = { "@base", "@container", "@context", "@direction", "@graph", "@id", "@import", "@included", "@index", "@json", "@language", "@list",
                         "@nest", "@none", "@prefix", "@propagate", "@protected", "@reverse", "@set", "@type", "@value", "@version", "@vocab" };

  for (int ix = 0; ix < (int) (sizeof(yesV) / sizeof(yesV[0])); ix++)
  {
    char longer[32];

    COR_CHECK(corLdKeywordIs(yesV[ix]) == true);
    COR_CHECK(corLdKeywordIs(&yesV[ix][1]) == false);
    snprintf(longer, sizeof(longer), "%sx", yesV[ix]);
    COR_CHECK(corLdKeywordIs(longer) == false);
  }

  COR_CHECK(corLdKeywordIs(NULL) == false);
  COR_CHECK(corLdKeywordIs("") == false);
  COR_CHECK(corLdKeywordIs("@") == false);
  COR_CHECK(corLdKeywordIs("@xyz") == false);
}


COR_TEST(alreadyExpanded)                                               // and nothing past the end is read: each value in a block of its size
{
  struct { const char* value; bool expanded; } caseV[] =
  {
    { "http://a", true  }, { "https://a", true  }, { "urn:a", true  }, { "@id", true  }, { "@", true }, { "urn:", true }, { "http://", true },
    { "http:/a", false }, { "https:/a", false }, { "httpx://a", false }, { "urna:", false }, { "ftp://a", false }, { "a:b", false },
    { "", false }, { "h", false }, { "ht", false }, { "htt", false }, { "http", false }, { "https", false }, { "https:", false }, { "http:", false },
    { "u", false }, { "ur", false }, { "urn", false }
  };

  for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix++)
  {
    int   size = strlen(caseV[ix].value) + 1;
    char* copy = memcpy(malloc(size), caseV[ix].value, size);

    COR_CHECK_INT(corLdAlreadyExpanded(copy), caseV[ix].expanded);
    free(copy);
  }
  COR_CHECK(corLdAlreadyExpanded(NULL) == false);
}


COR_TEST(valueObjects)
{
  struct { const char* json; bool is; const char* error; } caseV[] =
  {
    { "{'@value': 1}",                          true,  NULL },
    { "{'@value': 1, '@type': 'xsd:integer'}",  true,  NULL },
    { "{'@type': 'x'}",                         true,  "a JSON-LD value object must have '@value'" },
    { "{'@value': 1, '@type': 5}",              true,  "the '@type' of a JSON-LD value object must be a string" },
    { "{'a': 1, '@value': 1}",                  true,  "a JSON-LD value object accepts only '@value' and '@type'" },
    { "{'@value': 1, '@language': 'en'}",       true,  "a JSON-LD value object accepts only '@value' and '@type'" },
    { "{'a': 1}",                               false, "a JSON-LD value object accepts only '@value' and '@type'" },
    { "{}",                                     false, "a JSON-LD value object must have '@value'" }
  };

  for (int ix = 0; ix < 8; ix++)
  {
    CorNode* treeP   = testTree(caseV[ix].json);
    char*    detailP = NULL;

    COR_CHECK_INT(corLdValueObjectIs(treeP), caseV[ix].is);
    COR_CHECK_INT(corLdValueObjectCheck(treeP, &detailP), caseV[ix].error == NULL);
    COR_CHECK_STR(detailP, caseV[ix].error);
  }

  CorNode* noNameP = testTree("{'a': 1, '@value': 2}");
  noNameP->value.head->name = NULL;
  COR_CHECK(corLdValueObjectIs(noNameP) == true);
  COR_CHECK(corLdValueObjectIs(NULL) == false);
  COR_CHECK(corLdValueObjectIs(testTree("['@value']")) == false);
}


#if defined(__linux__)    // mocks
static char* noMemory(CorAlloc* kaP, unsigned long long size)
{
  return NULL;
}

COR_TEST(outOfMemory)
{
  testInit();
  corAllocMock = noMemory;
  COR_CHECK(expand(NULL, "speed") == NULL);
}
#endif  // mocks
