//
// FILE            corLdUrlResolveTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corLdUrlResolve.h"

#include "mocks.h"                      // corAllocMock
#include "testJsonld.h"                 // testArena


static const char* resolve(const char* base, const char* ref)
{
  return corLdUrlResolve(base, ref, &testArena);
}


COR_TEST(rfc3986Examples)                                               // RFC 3986 § 5.4.1 and § 5.4.2, but for the empty reference
{
  const char* base    = "http://a/b/c/d;p?q";
  const char* caseV[] =
  {
    "g:h",           "g:h",
    "g",             "http://a/b/c/g",
    "./g",           "http://a/b/c/g",
    "g/",            "http://a/b/c/g/",
    "/g",            "http://a/g",
    "//g",           "http://g",
    "?y",            "http://a/b/c/d;p?y",
    "g?y",           "http://a/b/c/g?y",
    "#s",            "http://a/b/c/d;p?q#s",
    "g#s",           "http://a/b/c/g#s",
    "g?y#s",         "http://a/b/c/g?y#s",
    ";x",            "http://a/b/c/;x",
    "g;x",           "http://a/b/c/g;x",
    "g;x?y#s",       "http://a/b/c/g;x?y#s",
    ".",             "http://a/b/c/",
    "./",            "http://a/b/c/",
    "..",            "http://a/b/",
    "../",           "http://a/b/",
    "../g",          "http://a/b/g",
    "../..",         "http://a/",
    "../../",        "http://a/",
    "../../g",       "http://a/g",
    "../../../g",    "http://a/g",
    "../../../../g", "http://a/g",
    "/./g",          "http://a/g",
    "/../g",         "http://a/g",
    "g.",            "http://a/b/c/g.",
    ".g",            "http://a/b/c/.g",
    "g..",           "http://a/b/c/g..",
    "..g",           "http://a/b/c/..g",
    "./../g",        "http://a/b/g",
    "./g/.",         "http://a/b/c/g/",
    "g/./h",         "http://a/b/c/g/h",
    "g/../h",        "http://a/b/c/h",
    "g;x=1/./y",     "http://a/b/c/g;x=1/y",
    "g;x=1/../y",    "http://a/b/c/y",
    "g?y/./x",       "http://a/b/c/g?y/./x",
    "g?y/../x",      "http://a/b/c/g?y/../x",
    "g#s/./x",       "http://a/b/c/g#s/./x",
    "g#s/../x",      "http://a/b/c/g#s/../x",
  };

  for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix += 2)
    COR_CHECK_STR(resolve(base, caseV[ix]), caseV[ix + 1]);
}


COR_TEST(bases)
{
  COR_CHECK_STR(resolve("https://a.b/x/y/compound.jsonld", "sub.jsonld"), "https://a.b/x/y/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b", "sub.jsonld"), "https://a.b/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b", "../sub.jsonld"), "https://a.b/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b", "/sub.jsonld"), "https://a.b/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b", "?q"), "https://a.b?q");
  COR_CHECK_STR(resolve("https://a.b?x=/y/z", "sub.jsonld"), "https://a.b/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b/c?x=/y/z", "sub.jsonld"), "https://a.b/sub.jsonld");
  COR_CHECK_STR(resolve("https://a.b/c/d#x/y", "#z"), "https://a.b/c/d#z");
  COR_CHECK_STR(resolve("https://a.b/c/d?q#x/y", "#z"), "https://a.b/c/d?q#z");
  COR_CHECK_STR(resolve("https://a.b/c/", "//d.e/../f"), "https://d.e/f");
}


COR_TEST(untouched)                                                     // absolute, or nothing to resolve against
{
  const char* refV[] = { "http://x.org/c", "urn:a:b", "a+b-c.9:x" };

  for (int ix = 0; ix < 3; ix++)
    COR_CHECK(resolve("https://a.b/c", refV[ix]) == refV[ix]);

  COR_CHECK_STR(resolve(NULL, "sub"), "sub");
  COR_CHECK_STR(resolve("urn:a:b", "sub"), "sub");
  COR_CHECK_STR(resolve("https://a.b/c", ""), "");
  COR_CHECK_STR(resolve("https://a.b/c", NULL), NULL);
}


COR_TEST(notASchemeAfterAll)
{
  COR_CHECK_STR(resolve("https://a.b/c", "x_y:z"), "https://a.b/x_y:z");
  COR_CHECK_STR(resolve("https://a.b/c", "9a:z"), "https://a.b/9a:z");
  COR_CHECK_STR(resolve("https://a.b/c", "\xc3\xa5:z"), "https://a.b/\xc3\xa5:z");
  COR_CHECK_STR(resolve("https://a.b/c", "a\xc3\xa5:z"), "https://a.b/a\xc3\xa5:z");
}


#if defined(__linux__)    // mocks
static char* noMemory(CorAlloc* kaP, unsigned long long size)
{
  return NULL;
}

COR_TEST(outOfMemory)
{
  corAllocMock = noMemory;
  COR_CHECK_STR(resolve("https://a.b/c", "sub"), "sub");
}
#endif  // mocks
