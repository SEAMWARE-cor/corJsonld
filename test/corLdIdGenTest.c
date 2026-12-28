//
// FILE            corLdIdGenTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdIdGen.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testArena, testStore


COR_TEST(format)
{
  unsigned long n;
  long long     ts;
  int           end = 0;
  char*         id  = corLdIdGenerate(&testArena);

  COR_CHECK_INT(sscanf(id, "urn:ngsi-ld:Context:%lu-%lld%n", &n, &ts, &end), 2);
  COR_CHECK_INT(end, strlen(id));
  COR_CHECK_INT(n, 1);
  COR_CHECK(ts > 1700000000);
}


#define THREADS  8
#define IDS      200

static char* idV[THREADS][IDS];

static void* generate(void* arg)
{
  for (int ix = 0; ix < IDS; ix++)
    ((char**) arg)[ix] = corLdIdGenerate(&testStore);

  return NULL;
}

static int compare(const void* a, const void* b)
{
  return strcmp(*(char* const*) a, *(char* const*) b);
}

COR_TEST(uniqueBetweenThreads)
{
  pthread_t threadV[THREADS];

  for (int ix = 0; ix < THREADS; ix++)
    pthread_create(&threadV[ix], NULL, generate, idV[ix]);
  for (int ix = 0; ix < THREADS; ix++)
    pthread_join(threadV[ix], NULL);

  char** allV = &idV[0][0];
  int    same = 0;

  qsort(allV, THREADS * IDS, sizeof(char*), compare);
  for (int ix = 1; ix < THREADS * IDS; ix++)
    same += (strcmp(allV[ix - 1], allV[ix]) == 0);

  COR_CHECK_INT(same, 0);
}


#if defined(__linux__)    // mocks
static char* noMemory(CorAlloc* kaP, unsigned long long size)
{
  return NULL;
}

COR_TEST(outOfMemory)
{
  corAllocMock = noMemory;
  COR_CHECK(corLdIdGenerate(&testArena) == NULL);
}
#endif  // mocks
