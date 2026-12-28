//
// FILE            corLdCoreLookupTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdCoreLookup.h"

#include "testJsonld.h"                 // testInit


static const char* lookup(const char* name)                             // the name of the core term, "" for none
{
  CorLdItem* itemP = corLdCoreLookup(name);

  return (itemP != NULL) ? itemP->name : "";
}


COR_TEST(everySpelling)
{
  testInit();

  COR_CHECK_STR(lookup("observedAt"), "observedAt");
  COR_CHECK_STR(lookup(CORE "observedAt"), "observedAt");
  COR_CHECK_STR(lookup("ngsi-ld:observedAt"), "observedAt");
  COR_CHECK_STR(lookup("geojson:Point"), "Point");
  COR_CHECK_STR(lookup("value"), "value");
  COR_CHECK_STR(lookup("ngsi-ld:hasValue"), "value");
  COR_CHECK_STR(lookup("ngsi-ld:"), "ngsi-ld");                         // the prefix is a term as well
  COR_CHECK_STR(lookup("@id"), "id");
  COR_CHECK_STR(lookup("@type"), "type");
}


COR_TEST(notOfTheCore)
{
  char longName[1000];
  char longSuffix[1000];

  testInit();
  memset(longName, 'x', sizeof(longName));
  strcpy(&longName[900], ":y");
  memset(longSuffix, 'x', sizeof(longSuffix));
  memcpy(longSuffix, "ngsi-ld:", 8);
  longSuffix[999] = 0;

  const char* nameV[] = { NULL, "", "speed", "@vocab", "http://a.org/x", "http:x", "https:x", "urn:x", "ngsi-ld://x", "ngsi-ld:speed",
                          ":x", ":", "://", "no:x", "entity:Id", "error:s", longName, longSuffix };

  for (int ix = 0; ix < (int) (sizeof(nameV) / sizeof(nameV[0])); ix++)
    COR_CHECK_STR(lookup(nameV[ix]), "");
}


COR_TEST(notInitialized)
{
  COR_CHECK_STR(lookup("observedAt"), "");
  COR_CHECK_STR(lookup("ngsi-ld:observedAt"), "");
  COR_CHECK_STR(lookup(CORE "observedAt"), "");
}


COR_TEST(asTheExpansion)                                                // for every core term in all its spellings, corLdExpand finds the same
{
  testInit();
  CorHashTable* tableP = corLdCorePristine()->nameHT;
  int           terms  = 0;

  for (int slot = 0; slot < tableP->arraySize; slot++)
  {
    for (CorHashListItem* listP = tableP->array[slot]; listP != NULL; listP = listP->next)
    {
      CorLdItem*  itemP   = listP->data;
      const char* nameV[] = { itemP->name, itemP->id };

      for (int ix = 0; ix < 2; ix++)
      {
        CorLdItem* expandItemP;

        corLdExpand(NULL, nameV[ix], &testArena, &expandItemP, NULL);
        COR_CHECK_STR(lookup(nameV[ix]), itemP->name);
        COR_CHECK_STR(expandItemP->name, itemP->name);
      }
      ++terms;
    }
  }

  COR_CHECK(terms > 150);
}
