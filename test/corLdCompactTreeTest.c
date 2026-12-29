//
// FILE            corLdCompactTreeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdCompactTree.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testInit, testContext, testTree, testText


static const char* compact(CorLdContext* contextP, const char* json)
{
  CorNode* treeP = testTree(json);

  corLdCompactTreeWith(treeP, contextP, &testArena);
  return testText(treeP);
}


COR_TEST(entity)
{
  testInit();
  CorLdContext* contextP = testContext("{'speed': 'http://a.org/speed', 'T': 'http://a.org/T', 'ex': 'http://x.org/'}");

  COR_CHECK_STR(compact(contextP, "{'id': 'urn:e:1', 'type': 'http://a.org/T', 'http://a.org/speed': {'type': 'Property', 'value': 1, 'http://x.org/q': 2}, '" VOCAB "w': 3}"),
                "{'id':'urn:e:1','type':'T','speed':{'type':'Property','value':1,'ex:q':2},'w':3}");
  COR_CHECK_STR(compact(contextP, "[{'type': ['http://a.org/T', 5]}, 6]"), "[{'type':['T',5]},6]");
}


COR_TEST(withTheCore)
{
  testInit();
  CorNode* treeP = testTree("{'" VOCAB "a': 1, 'http://a.org/b': 2}");

  corLdCompactTree(treeP, &testArena);
  COR_CHECK_STR(testText(treeP), "{'a':1,'http://a.org/b':2}");
}


COR_TEST(nothingToCompact)
{
  testInit();
  CorNode* textP = testTree("{'a': 'text'}")->value.head;

  corLdCompactTreeWith(NULL, corLdCoreContext(), &testArena);
  corLdCompactTreeWith(textP, corLdCoreContext(), &testArena);
  COR_CHECK_STR(textP->value.s, "text");
  COR_CHECK_STR(compact(NULL, "{'" VOCAB "a': 1}"), "{'" VOCAB "a':1}");
  COR_CHECK_STR(compact(corLdCoreContext(), "{'@id': 'x', '@value': {'" VOCAB "a': 1}}"), "{'@id':'x','@value':{'" VOCAB "a':1}}");

  CorNode* noNameP = testTree("{'a': 1, '" VOCAB "b': 2}");
  noNameP->value.head->name = NULL;
  corLdCompactTree(noNameP, &testArena);
  COR_CHECK_STR(noNameP->value.tail->name, "b");
}


COR_TEST(jsonIsLeftAsItIs)                                              // whatever its keys: json, and any term the context types @json
{
  testInit();
  CorLdContext* contextP = testContext("{'opts': {'@id': 'http://a.org/opts', '@type': '@json'}}");

  COR_CHECK_STR(compact(contextP, "{'json': {'" VOCAB "a': 1}}"), "{'json':{'" VOCAB "a':1}}");
  COR_CHECK_STR(compact(contextP, "{'http://a.org/opts': [{'" VOCAB "a': 1}]}"), "{'opts':[{'" VOCAB "a':1}]}");
  COR_CHECK_STR(compact(contextP, "{'previousJson': {'" VOCAB "a': 1}}"), "{'previousJson':{'" VOCAB "a':1}}");
  COR_CHECK_STR(compact(contextP, "{'languageMap': {'" VOCAB "a': 1}}"), "{'languageMap':{'" VOCAB "a':1}}");
}


COR_TEST(indexMapsAndArrays)
{
  testInit();
  COR_CHECK_STR(compact(corLdCoreContext(), "{'dataset': {'" VOCAB "d': {'" VOCAB "a': 1}, 'e': 2}}"), "{'dataset':{'" VOCAB "d':{'a':1},'e':2}}");
  COR_CHECK_STR(compact(corLdCoreContext(), "{'languageMaps': [[{'languageMap': {'en': 1}, '" VOCAB "a': 1}, 't'], 5]}"),
                "{'languageMaps':[[{'languageMap':{'en':1},'a':1},'t'],5]}");
}


COR_TEST(vocabTypedValues)
{
  testInit();
  CorLdContext* contextP = testContext("{'a': 'http://a.org/a'}");

  COR_CHECK_STR(compact(contextP, "{'watchedAttributes': ['http://a.org/a', '" VOCAB "b', 'location', 5], 'attributeName': 'http://a.org/a', 'typeNames': 5}"),
                "{'watchedAttributes':['a','b','location',5],'attributeName':'a','typeNames':5}");
}


static int bracket(const char* term, const char* value)
{
  const char* p = strchr(value, '[');

  return (p != NULL) ? p - value : -1;
}

COR_TEST(valueSuffix)
{
  testInit();
  corLdSetVocabValueSuffix(bracket);

  CorLdContext* contextP = testContext("{'a': 'http://a.org/a', 'averyveryverylongprefix': 'urn:a:', 'b': 'http://b.org/b'}");
  COR_CHECK_STR(compact(contextP, "{'watchedAttributes': ['http://a.org/a[x.y]', '" VOCAB "speed[x]', 'location[x]', '" VOCAB "w', '[x]', '" VOCAB "b[x]']}"),
                "{'watchedAttributes':['a[x.y]','speed[x]','location[x]','w','[x]','ngsi-ld:default-context/b[x]']}");
  COR_CHECK_STR(compact(contextP, "{'watchedAttributes': 'urn:a:b[x]'}"), "{'watchedAttributes':'urn:a:b[x]'}");    // compacted, it would be longer
}


COR_TEST(theInverseOfExpansion)
{
  const char* contextV[] =
  {
    "{}",
    "{'a': 'http://a.org/a', 'T': 'http://a.org/T', 'ex': 'http://x.org/', 'location': 'http://a.org/location', 'j': {'@id': 'http://a.org/j', '@type': '@json'}}",
    "[{'a': 'http://a.org/a', 'T': 'http://b.org/T'}, {'a': 'http://b.org/a', 'ex': '" VOCAB "', 'x': {'@type': '@vocab'}}]"
  };
  const char* treeV[] =
  {
    "{'id':'urn:e:1','type':'T','a':{'type':'Property','value':{'a':1,'b':[{'c':2}]},'observedAt':'t'},'b':1}",
    "{'type':['T','U'],'location':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]}}}",
    "{'a':{'type':'LanguageProperty','languageMap':{'en':'a','location':'b'}},'b':{'type':'JsonProperty','json':{'a':{'type':'T'}}}}",
    "{'type':'Subscription','watchedAttributes':['a','b','location'],'entities':[{'type':'T'}],'notification':{'attributes':['a']}}",
    "{'a':[{'type':'Property','value':1,'datasetId':'urn:d:1'},{'type':'VocabProperty','vocab':['a','b']}],'j':{'a':1},'x':'a'}",
    "{'a':{'dataset':{'urn:d:1':{'value':1,'b':2},'@none':{'value':3}}}}"
  };

  testInit();
  for (int ix = 0; ix < 18; ix++)
  {
    CorLdContext* contextP = testContext(contextV[ix / 6]);
    CorNode*      treeP    = testTree(treeV[ix % 6]);

    corLdExpandTree(treeP, contextP, &testArena);
    corLdCompactTreeWith(treeP, contextP, &testArena);
    COR_CHECK_STR(testText(treeP), treeV[ix % 6]);
  }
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
  CorNode*      treeP    = testTree("{'http://x.org/a': 1, '" VOCAB "b': 2}");

  corAllocMock = noMemory;
  corLdCompactTreeWith(treeP, contextP, &testArena);
  corAllocMock = NULL;
  COR_CHECK_STR(testText(treeP), "{'http://x.org/a':1,'b':2}");
}
#endif  // mocks
