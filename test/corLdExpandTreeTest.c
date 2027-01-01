//
// FILE            corLdExpandTreeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdExpandTree.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext, testTree, testText


static CorLdContext* returnedP;

static const char* expand(CorLdContext* contextP, const char* json)
{
  CorNode* treeP = testTree(json);

  returnedP = corLdExpandTree(treeP, contextP, &testArena);
  return testText(treeP);
}

static const char* expandEntity(CorLdContext* contextP, const char* json)
{
  CorNode* treeP = testTree(json);

  returnedP = corLdExpandEntityTree(treeP, contextP, &testArena);
  return testText(treeP);
}


COR_TEST(entity)
{
  testInit();
  CorLdContext* contextP = testContext("{'speed': 'http://a.org/speed', 'T': 'http://a.org/T', 'ex': 'http://x.org/'}");

  COR_CHECK_STR(expand(contextP, "{'id': 'urn:e:1', 'type': 'T', 'speed': {'type': 'Property', 'value': 1, 'ex:q': {'type': 'Property', 'value': 2}}, 'w': 3}"),
                "{'id':'urn:e:1','type':'http://a.org/T','http://a.org/speed':{'type':'Property','value':1,'http://x.org/q':{'type':'Property','value':2}},'" VOCAB "w':3}");
  COR_CHECK(returnedP == contextP);
  COR_CHECK_STR(expand(NULL, "{'type': ['T', 'ngsi-ld:Property', 5]}"), "{'type':['" VOCAB "T','Property',5]}");
  COR_CHECK(returnedP == corLdCoreContext());
}


COR_TEST(flagsAndTermIds)
{
  const char* nameV[300];
  int         count = 1;

  testInit();
  CorHashTable* tableP = corLdCorePristine()->nameHT;
  for (int slot = 0; slot < tableP->arraySize; slot++)
  {
    for (CorHashListItem* listP = tableP->array[slot]; listP != NULL; listP = listP->next)
      nameV[count++] = ((CorLdItem*) listP->data)->name;
  }
  COR_CHECK_INT(corLdCoreTermIdsSet(nameV, count, &testStore, NULL), 0);

  CorNode* treeP = testTree("{'observedAt': 'x', 'https://uri.etsi.org/ngsi-ld/observedAt': 'x', 'ngsi-ld:speed': 1, 'speed': 1, 'value': 1}");
  CorNode* lastP = treeP->value.tail;

  corLdExpandTree(treeP, testContext("{}"), &testArena);

  CorNode* nodeP = treeP->value.head;
  int      id    = nodeP->termId;
  COR_CHECK_STR(nameV[id], "observedAt");
  COR_CHECK_INT(nodeP->flags, KJF_CORE_TERM | KJF_ATTR_TERM);

  nodeP = nodeP->next;                                                  // the IRI of the same term
  COR_CHECK_STR(nodeP->name, "observedAt");
  COR_CHECK_INT(nodeP->termId, id);
  COR_CHECK_INT(nodeP->flags, KJF_CORE_TERM | KJF_ATTR_TERM);

  nodeP = nodeP->next;                                                  // through a prefix of the core, but no term
  COR_CHECK_INT(nodeP->flags, KJF_CORE_TERM);
  COR_CHECK_INT(nodeP->termId, 0);
  COR_CHECK_INT(nodeP->next->flags, 0);
  COR_CHECK_INT(KJF_VK_ID(lastP->flags), KJF_VK_VALUE);

  // A name the user's context gives a core IRI, in any of the core's namespaces: stamped "no core term" by the parser, to be looked up again
  CorLdContext* contextP = testContext("{'a': 'Polygon', 'b': 'ngsi-ld:speed', 'c': 'http://a.org/c'}");
  nodeP = testTree("{'a': 1, 'b': 1, 'c': 1}");
  for (CorNode* memberP = nodeP->value.head; memberP != NULL; memberP = memberP->next)
    memberP->termId = 0x8000;
  corLdExpandTree(nodeP, contextP, &testArena);
  COR_CHECK_STR(nodeP->value.head->name, "https://purl.org/geojson/vocab#Polygon");
  COR_CHECK_INT(nodeP->value.head->termId, 0);
  COR_CHECK_INT(nodeP->value.head->next->termId, 0);
  COR_CHECK_INT(nodeP->value.tail->termId, 0x8000);

  nodeP         = testTree("{'whatever': {'speed': 1}}");               // the parser has set the id: the name is not looked at
  nodeP->value.head->termId = id;
  corLdExpandTree(nodeP, NULL, &testArena);
  COR_CHECK_STR(nodeP->value.head->name, "observedAt");
}


COR_TEST(decoupledTerms)                                                // JSON-LD 1.1 API § 5.1.2, steps 13.3 and 13.4.4.4
{
  testInit();
  CorLdContext* contextP = testContext("{'a': null, 'b': 'http://a.org/b', 'ex': 'http://x.org/', 'ex:a': null}");

  COR_CHECK_STR(expand(contextP, "{'a': 1, 'b': 2, 'ex:a': 3}"), "{'http://a.org/b':2}");
  COR_CHECK_STR(expand(contextP, "{'type': 'a', 'b': 2}"), "{'http://a.org/b':2}");
  COR_CHECK_STR(expand(contextP, "{'type': ['a', 'b', 'a']}"), "{'type':['http://a.org/b']}");
}


COR_TEST(ownContext)                                                    // the tree's @context: used, and removed
{
  testInit();
  testWeb("http://a.org/c", "{'@context': {'a': 'http://a.org/a'}}");

  COR_CHECK_STR(expand(NULL, "{'@context': 'http://a.org/c', 'a': 1}"), "{'http://a.org/a':1}");
  COR_CHECK_STR(returnedP->url, "http://a.org/c");
  COR_CHECK_STR(expand(testContext("{'a': 'http://b.org/a'}"), "{'a': 1, '@context': [{'b': 'http://a.org/b'}], 'b': 2}"), "{'" VOCAB "a':1,'http://a.org/b':2}");
  COR_CHECK_STR(expand(testContext("{'a': 'http://b.org/a'}"), "{'a': 1, '@context': null}"), "{'" VOCAB "a':1}");
}


COR_TEST(batch)                                                         // each element its own @context, or else the request's
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://r.org/a'}");

  COR_CHECK_STR(expand(contextP, "['urn:e:1', {'a': 1, '@context': {'a': 'http://1.org/a'}}, {'a': 2}, {'a': 3, '@context': {}}]"),
                "['urn:e:1',{'http://1.org/a':1},{'http://r.org/a':2},{'" VOCAB "a':3}]");
  COR_CHECK_STR(testExpand(returnedP, "a"), "http://1.org/a");
  COR_CHECK_STR(expand(contextP, "['urn:e:1', 5]"), "['urn:e:1',5]");
  COR_CHECK(returnedP == contextP);
}


COR_TEST(otherTrees)
{
  COR_CHECK_STR(expand(NULL, "{'a': 1}"), "{'a':1}");                   // not initialized: no context at all
  COR_CHECK(returnedP == NULL);
  COR_CHECK_STR(expand(NULL, "[{'a': 1}]"), "[{'a':1}]");
  COR_CHECK(returnedP == NULL);

  testInit();
  CorNode* textP = testTree("{'a': 'text'}")->value.head;
  COR_CHECK(corLdExpandTree(textP, NULL, &testArena) == NULL);
  COR_CHECK(corLdExpandTree(NULL, NULL, &testArena) == NULL);

  CorNode* noNameP = testTree("{'a': {'@type': 'x', '@value': 1, 'b': 1, 'c': 2}}");    // a member without name, as only a hand-made tree has
  noNameP->value.head->value.head->next->next->name = NULL;
  corLdExpandTree(noNameP, NULL, &testArena);
  COR_CHECK_STR(noNameP->value.head->value.tail->name, VOCAB "c");
}


COR_TEST(jsonIsTakenVerbatim)
{
  testInit();
  CorLdContext* contextP = testContext("{'opts': {'@id': 'http://a.org/opts', '@type': '@json'}, 'l': {'@id': 'http://a.org/l', '@container': '@language'}}");

  COR_CHECK_STR(expand(contextP, "{'json': {'a': [{'type': 'b'}]}}"), "{'json':{'a':[{'type':'b'}]}}");
  COR_CHECK_STR(expand(contextP, "{'opts': {'a': 1}}"), "{'http://a.org/opts':{'a':1}}");
  COR_CHECK_STR(expand(contextP, "{'languageMap': {'en': 'a', 'es-419': ['b']}}"), "{'languageMap':{'en':'a','es-419':['b']}}");
  COR_CHECK_STR(expand(contextP, "{'l': {'en': 'a'}}"), "{'http://a.org/l':{'en':'a'}}");
  COR_CHECK_STR(expand(contextP, "{'b': {'@type': '@json', '@value': {'a': 1}}}"), "{'" VOCAB "b':{'@type':'@json','@value':{'a':1}}}");
  COR_CHECK_STR(expand(contextP, "{'@type': '@json', 'a': 1}"), "{'@type':'@json','a':1}");
  COR_CHECK_STR(expand(contextP, "{'value': [{'@type': '@json', 'a': 1}, {'b': 2}]}"), "{'value':[{'@type':'@json','a':1},{'" VOCAB "b':2}]}");
}


COR_TEST(indexMaps)                                                     // the keys are index strings, their values nodes
{
  testInit();
  COR_CHECK_STR(expand(NULL, "{'dataset': {'urn:d:1': {'a': 1}, 'a': 2}}"), "{'dataset':{'urn:d:1':{'" VOCAB "a':1},'a':2}}");
}


COR_TEST(nestedArrays)
{
  testInit();
  COR_CHECK_STR(expand(NULL, "{'valueList': [[{'a': 1}, [[{'b': {'c': 2}}]]], 3]}"),
                "{'valueList':[[{'" VOCAB "a':1},[[{'" VOCAB "b':{'" VOCAB "c':2}}]]],3]}");
}


static int         checks;
static const char* checked[16];
static const char* datatype[16];

static bool keywordCheck(const char* name)
{
  checked[checks++] = name;
  return strcmp(name, "@bad") != 0;
}

COR_TEST(keywords)                                                      // left alone; what only looks like one is asked about - but not in a value
{
  testInit();
  COR_CHECK_STR(expand(NULL, "{'@madeUp': {'a': 1}, 'b': 2}"), "{'@madeUp':{'a':1},'" VOCAB "b':2}");

  corLdSetKeywordCheck(keywordCheck);
  COR_CHECK_STR(expand(NULL, "{'@id': 'x', '@madeUp': {'a': 1}, 'value': {'@inside': 1}, '@bad': 1, 'b': 2}"),
                "{'@id':'x','@madeUp':{'a':1},'value':{'@inside':1},'@bad':1,'b':2}");
  COR_CHECK_INT(checks, 2);
  COR_CHECK_STR(checked[0], "@madeUp");
  COR_CHECK_STR(checked[1], "@bad");
}


static bool letters(const char* name)
{
  return strchr(name, '-') == NULL;
}

COR_TEST(nameCheckNotInsideValues)
{
  testInit();
  corLdSetVocabExpandCheck(letters);
  COR_CHECK_STR(expand(NULL, "{'a-b': {'value': {'c-d': 1}, 'e-f': 2}}"), "{'a-b':{'value':{'" VOCAB "c-d':1},'e-f':2}}");
}


COR_TEST(vocabTypedValues)                                              // names stay short if they are the core's, terms get their IRI
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://a.org/a'}");

  COR_CHECK_STR(expand(contextP, "{'watchedAttributes': ['a', 'b', 'location', '', 5], 'attributeName': 'a'}"),
                "{'watchedAttributes':['http://a.org/a','" VOCAB "b','location','',5],'attributeName':'http://a.org/a'}");
  COR_CHECK_STR(expand(contextP, "{'valueType': 'langString', 'objectType': ['Point', 'a'], 'vocab': '', 'previousVocab': 'Property'}"),
                "{'valueType':'http://www.w3.org/1999/02/22-rdf-syntax-ns#langString','objectType':['https://purl.org/geojson/vocab#Point','http://a.org/a'],"
                "'vocab':'','previousVocab':'" CORE "Property'}");

  COR_CHECK_STR(corLdVocabValueExpand(contextP, "valueType", "Property", &testArena), CORE "Property");
  COR_CHECK_STR(corLdVocabValueExpand(contextP, "attributeName", "Property", &testArena), "Property");
  COR_CHECK_STR(corLdVocabValueExpand(contextP, NULL, "Property", &testArena), "Property");
  COR_CHECK_STR(corLdVocabValueExpand(contextP, "valueType", "a", &testArena), "http://a.org/a");
  COR_CHECK_STR(corLdVocabValueExpand(contextP, "valueType", "type", &testArena), "@type");
}


COR_TEST(applicationTermsHaveNoIri)
{
  testInit();
  CorLdCoreTerm termV[] = { { "bridge", NULL }, { "bridgeNames", "@vocab" }, { NULL, NULL } };

  COR_CHECK_INT(corLdCoreTermsAdd(termV, &testStore), 2);
  COR_CHECK_STR(corLdVocabValueExpand(NULL, "valueType", "bridge", &testArena), "bridge");
  COR_CHECK_STR(expand(NULL, "{'bridge': {'a': 1}, 'bridgeNames': ['a']}"), "{'bridge':{'" VOCAB "a':1},'bridgeNames':['" VOCAB "a']}");
}


static int bracket(const char* term, const char* value)
{
  const char* p = strchr(value, '[');

  return ((p != NULL) && (strcmp(term, "watchedAttributes") == 0)) ? p - value : -1;
}

COR_TEST(valueSuffix)
{
  testInit();
  corLdSetVocabValueSuffix(bracket);
  COR_CHECK_STR(expand(testContext("{'a': 'http://a.org/a'}"), "{'watchedAttributes': ['a[x]', 'b', '[y]', 'location[z]'], 'attributeName': 'a[x]'}"),
                "{'watchedAttributes':['http://a.org/a[x]','" VOCAB "b','" VOCAB "[y]','location[z]'],'attributeName':'" VOCAB "a[x]'}");

  corLdSetVocabExpandCheck(letters);
  COR_CHECK_STR(expand(NULL, "{'watchedAttributes': ['a-b[x]', 'c-d']}"), "{'watchedAttributes':['a-b[x]','c-d']}");
}


static bool valueCheck(const char* term, const char* type, CorNode* valueP)
{
  checked[checks]    = term;
  datatype[checks++] = type;
  return true;
}

COR_TEST(valuesOfADatatype)                                             // each scalar to the application's check
{
  testInit();
  CorLdContext* contextP = testContext("{'n': {'@id': 'http://a.org/n', '@type': 'xsd:integer'}, 'u': {'@id': 'http://a.org/u', '@type': '@id'}}");

  expand(contextP, "{'n': 1}");                                         // no check registered
  expand(contextP, "{'a': {'@type': 'DateTime', '@value': 'x'}}");
  corLdSetValueCheck(valueCheck);

  COR_CHECK_STR(expand(contextP, "{'n': [1, {'a': 2}, [3], 'x'], 'u': 'y', 'observedAt': 'z', 'createdAt': {'a': 1}}"),
                "{'http://a.org/n':[1,{'" VOCAB "a':2},[3],'x'],'http://a.org/u':'y','observedAt':'z','createdAt':{'" VOCAB "a':1}}");
  COR_CHECK_INT(checks, 3);
  COR_CHECK_STR(checked[0], "n");
  COR_CHECK_STR(datatype[0], "xsd:integer");
  COR_CHECK_STR(checked[2], "observedAt");
  COR_CHECK_STR(datatype[2], "DateTime");

  checks = 0;
  expand(contextP, "{'a': {'@type': 'DateTime', '@value': 'x'}, 'mode': {'@value': 2, '@type': 'https://uri.etsi.org/ngsi-ld/DateTime'},"
                   " 'c': {'@type': 'xsd:integer', '@value': 3}, 'd': {'@type': 'xsd:integer', '@value': [4]}, 'e': {'@value': 5},"
                   " 'value': {'@type': 'DateTime', '@value': 'x'}, 'f': {'@type': 6, '@value': 6}}");
  COR_CHECK_INT(checks, 3);
  COR_CHECK_STR(checked[0], VOCAB "a");
  COR_CHECK_STR(datatype[0], "xsd:dateTime");
  COR_CHECK_STR(checked[1], "mode");
  COR_CHECK_STR(datatype[1], "xsd:dateTime");
  COR_CHECK_STR(datatype[2], "xsd:integer");

  checks = 0;                                                           // a term with a colon in its name has its type too
  expand(testContext("{'ex': 'http://x.org/', 'ex:age': {'@type': 'xsd:integer'}}"), "{'ex:age': 'old'}");
  COR_CHECK_INT(checks, 1);
}


COR_TEST(valueObjectsOfTypeVocab)
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://a.org/a'}");

  COR_CHECK_STR(expand(contextP, "{'x': {'@type': '@vocab', '@value': 'a'}, 'y': {'@type': '@vocab', '@value': ['a', '', 5, 'b']}, 'z': {'@type': '@vocab', '@value': ''}}"),
                "{'" VOCAB "x':{'@type':'@vocab','@value':'http://a.org/a'},'" VOCAB "y':{'@type':'@vocab','@value':['http://a.org/a','',5,'" VOCAB "b']},"
                "'" VOCAB "z':{'@type':'@vocab','@value':''}}");
}


COR_TEST(arrayReduction)                                                // an array of one is its element, unless the term keeps its arrays
{
  testInit();
  CorLdContext* contextP = testContext("{'s': {'@id': 'http://a.org/s', '@container': '@set'}, 'j': {'@id': 'http://a.org/j', '@type': '@json'}}");

  COR_CHECK_STR(expandEntity(contextP, "{'a': [1], 'b': [1, 2], 'c': [], 'd': [[1]], 'e': [{'f': [2]}]}"),
                "{'" VOCAB "a':1,'" VOCAB "b':[1,2],'" VOCAB "c':[],'" VOCAB "d':[1],'" VOCAB "e':{'" VOCAB "f':2}}");
  COR_CHECK_STR(expandEntity(contextP, "{'s': [1], 'j': [1], 'json': [1], 'valueList': [1], 'coordinates': [1], 'type': ['T'], 'languageMap': ['x']}"),
                "{'http://a.org/s':[1],'http://a.org/j':[1],'json':[1],'valueList':[1],'coordinates':[1],'type':'" VOCAB "T','languageMap':['x']}");
  COR_CHECK_STR(expandEntity(contextP, "{'languageMap': {'en': ['x'], 'es': ['y', 'z'], 'de': 'w'}}"), "{'languageMap':{'en':'x','es':['y','z'],'de':'w'}}");
  COR_CHECK_STR(expandEntity(contextP, "[{'a': [1]}]"), "[{'" VOCAB "a':1}]");
  COR_CHECK_STR(expand(contextP, "{'a': [1]}"), "{'" VOCAB "a':[1]}");
}


#if defined(__linux__)    // mocks
static int left = 0;                                                    // allocations until corAlloc fails

static char* allocUntil(CorAlloc* kaP, unsigned long long size)
{
  return (left-- > 0) ? __real_corAlloc(kaP, size) : NULL;
}

COR_TEST(outOfMemory)
{
  testInit();
  corLdSetVocabValueSuffix(bracket);

  for (int blocks = 0; blocks <= 4; blocks++)
  {
    CorNode* treeP = testTree("{'watchedAttributes': 'a[x]', 'b': 1}");

    left         = blocks;
    corAllocMock = allocUntil;
    corLdExpandTree(treeP, NULL, &testArena);
    corAllocMock = NULL;
    COR_CHECK_STR(treeP->value.head->value.s, (blocks < 3) ? "a[x]" : VOCAB "a[x]");
    COR_CHECK_STR(treeP->value.tail->name, (blocks < 4) ? "b" : VOCAB "b");
  }
}
#endif  // mocks
