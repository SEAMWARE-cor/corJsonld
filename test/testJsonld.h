#ifndef CORJSONLD_TEST_TESTJSONLD_H_
#define CORJSONLD_TEST_TESTJSONLD_H_

//
// FILE            testJsonld.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the tests of corJsonld share: the library initialized, contexts and trees from JSON text (single quotes for double
// ones), a "web" of documents to download from, and the errors reported
//
//   testInit();                                          the embedded core context, downloads from the web, errors recorded
//   testWeb("http://a.org/c", "{'@context': {...}}");    a document at a URL
//   CorLdContext* contextP = testContext("{'a': 'http://a.org/a'}");
//   testExpand(contextP, "a")                            -> "http://a.org/a"
//
#include <pthread.h>                    // pthread_mutex_t
#include <stdio.h>                      // snprintf
#include <stdlib.h>                     // malloc
#include <string.h>                     // strcmp, strlen

#include "corAlloc/corAlloc.h"          // corAlloc, corAllocThreadSafe
#include "corAlloc/corAllocBufferInit.h"    // corAllocBufferInit
#include "corAlloc/corAllocStrdup.h"    // corAllocStrdup
#include "corJson/corJsonCreate.h"      // corJsonCreate
#include "corJson/corJsonParse.h"       // corJsonParse
#include "corJson/corJsonRender.h"      // corJsonFastRender
#include "corJson/corJsonRenderSize.h"  // corJsonFastRenderSize
#include "corTree/corTreeLookup.h"      // corTreeLookup
#include "corJsonld/corJsonld.h"        // corLd*

#define CORE   "https://uri.etsi.org/ngsi-ld/"
#define VOCAB  "https://uri.etsi.org/ngsi-ld/default-context/"



typedef struct TestDocument
{
  const char* url;
  const char* body;
  int         status;
  int         downloads;
} TestDocument;

static CorAlloc         testStore;                  // what the library keeps
static CorAlloc         testArena;                  // a request's
static TestDocument     testDocumentV[256];
static int              testDocuments;
static pthread_mutex_t  testMutex = PTHREAD_MUTEX_INITIALIZER;
static int              testErrorStatus;
static int              testErrors;
static char             testErrorTitle[128];
static char             testErrorDetail[1024];

static __attribute__((constructor)) void testArenasInit(void)
{
  static char storeBuf[64];
  static char arenaBuf[64];

  corAllocBufferInit(&testStore, storeBuf, sizeof(storeBuf), 64 * 1024, NULL, "store");
  corAllocBufferInit(&testArena, arenaBuf, sizeof(arenaBuf), 64 * 1024, NULL, "arena");
  corAllocThreadSafe(&testStore);
}

static inline char* testQuotes(const char* text)    // a copy, in testArena, with " for '
{
  char* copy = corAllocStrdup(&testArena, text);

  for (char* p = copy; *p != 0; p++)
  {
    if (*p == '\'')
      *p = '"';
  }

  return copy;
}

static inline void testWeb(const char* url, const char* body)
{
  TestDocument* docP = &testDocumentV[testDocuments++];

  docP->url    = url;
  docP->body   = (body != NULL) ? testQuotes(body) : NULL;
  docP->status = 200;
}

static inline int testDownloads(const char* url)
{
  for (int ix = 0; ix < testDocuments; ix++)
  {
    if (strcmp(testDocumentV[ix].url, url) == 0)
      return testDocumentV[ix].downloads;
  }

  return -1;
}

static inline char* testDownload(const char* url, int* statusCodeP)
{
  char* body = NULL;

  *statusCodeP = 404;

  pthread_mutex_lock(&testMutex);
  for (int ix = 0; ix < testDocuments; ix++)
  {
    TestDocument* docP = &testDocumentV[ix];

    if (strcmp(docP->url, url) != 0)
      continue;

    docP->downloads += 1;
    *statusCodeP     = docP->status;

    if (docP->body != NULL)
    {
      int size = strlen(docP->body) + 1;

      body = malloc(size);                          // the exact size: reading past the end is seen
      memcpy(body, docP->body, size);
    }
    break;
  }
  pthread_mutex_unlock(&testMutex);

  return body;
}

static inline void testError(int status, const char* title, const char* detail)
{
  pthread_mutex_lock(&testMutex);
  testErrors      += 1;
  testErrorStatus  = status;
  snprintf(testErrorTitle,  sizeof(testErrorTitle),  "%s", title);
  snprintf(testErrorDetail, sizeof(testErrorDetail), "%s", detail);
  pthread_mutex_unlock(&testMutex);
}

static inline void testInit(void)
{
  if (corLdInit(&testStore, NULL, testDownload, testError) != 0)
    abort();
}

static inline CorNode* testTree(const char* text)
{
  static CorJson corJson;

  return corJsonParse(corJsonCreate(&corJson, &testArena), testQuotes(text));
}

static inline CorLdContext* testContext(const char* text)       // the @context itself: "{'a': ...}", "['http://...', {...}]", "null"
{
  char* document = corAlloc(&testArena, strlen(text) + 16);

  sprintf(document, "{'@context':%s}", text);
  return corLdContextFromTree(corTreeLookup(testTree(document), "@context"), &testArena, NULL);
}

static inline const char* testExpand(CorLdContext* contextP, const char* name)
{
  return corLdExpand(contextP, name, &testArena, NULL, NULL);
}

static inline const char* testCompact(CorLdContext* contextP, const char* iri)
{
  return corLdCompact(contextP, iri, &testArena);
}

static inline const char* testText(CorNode* treeP)              // the tree as JSON, with ' for "
{
  char* buf = corAlloc(&testArena, corJsonFastRenderSize(treeP) + 1);

  corJsonFastRender(treeP, buf);
  for (char* p = buf; *p != 0; p++)
  {
    if (*p == '"')
      *p = '\'';
  }

  return buf;
}

#endif  // CORJSONLD_TEST_TESTJSONLD_H_
