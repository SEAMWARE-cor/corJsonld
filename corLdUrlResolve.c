//
// FILE            corLdUrlResolve.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                 // bool, true, false
#include <string.h>                                  // strstr, strcspn, strlen, memcpy, memmove
#include <ctype.h>                                   // isalpha, isalnum

#include "corAlloc/CorAlloc.h"                       // CorAlloc
#include "corAlloc/corAlloc.h"                       // corAlloc

#include "corJsonld/corLdUrlResolve.h"                 // Own interface



// -----------------------------------------------------------------------------
//
// urlIsAbsolute - does the IRI reference start with a scheme?
//
// RFC 3986 § 3.1: scheme = ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":"
//
static bool urlIsAbsolute(const char* ref)
{
  if (isalpha((unsigned char) *ref) == 0)
    return false;

  for (const char* sP = &ref[1]; *sP != 0; sP++)
  {
    if (*sP == ':')
      return true;

    if ((isalnum((unsigned char) *sP) == 0) && (*sP != '+') && (*sP != '-') && (*sP != '.'))
      return false;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// dotSegmentsRemove - RFC 3986 § 5.2.4, in place: the '.' and '..' segments of a path that starts with '/'
//
// Returns the length of what is left.
//
static int dotSegmentsRemove(char* path, int len)
{
  int in  = 0;
  int out = 0;

  while (in < len)
  {
    int end = in + 1;                                             // The segment: path[in] is its '/', path[end] the next one

    while ((end < len) && (path[end] != '/'))
      ++end;

    int  segmentLen = end - in - 1;
    bool dot        = (segmentLen == 1) && (path[in + 1] == '.');
    bool dotDot     = (segmentLen == 2) && (path[in + 1] == '.') && (path[in + 2] == '.');

    if (dotDot == true)
    {
      while ((out > 0) && (path[--out] != '/'))                   // Back over the last segment kept, its '/' included
        ;
    }

    if ((dot == false) && (dotDot == false))
    {
      memmove(&path[out], &path[in], end - in);
      out += end - in;
    }
    else if (end == len)                                          // "/a/." and "/a/.." are directories: the '/' stays
      path[out++] = '/';

    in = end;
  }

  return out;
}



// -----------------------------------------------------------------------------
//
// corLdUrlResolve - resolve a relative IRI reference against a base URL
//
// A string inside an @context array is an IRI REFERENCE, not necessarily an absolute URL.
// JSON-LD resolves it against the base IRI (RFC 3986 § 5), and for a downloaded @context the base
// is the URL that very @context came from:
//
//   base:   https://a.b/x/y/compound.jsonld
//   ref:    sub.jsonld
//   result: https://a.b/x/y/sub.jsonld
//
// 'ref' is returned untouched when it is already absolute, and when there is no base to resolve
// against - an @context that arrived inline in a request body has no URL of its own.
//
const char* corLdUrlResolve(const char* base, const char* ref, CorAlloc* kaP)
{
  if ((base == NULL) || (ref == NULL) || (*ref == 0) || (urlIsAbsolute(ref) == true))
    return ref;

  const char* authorityP = strstr(base, "://");

  if (authorityP == NULL)  // Not a URL that can be taken apart - leave the reference alone
    return ref;

  authorityP = &authorityP[3];

  //
  // What the base has: scheme://authority, path, ?query (its fragment never counts)
  //
  const char* pathP  = &authorityP[strcspn(authorityP, "/?#")];
  const char* queryP = &pathP[strcspn(pathP, "?#")];
  const char* endP;                                // What to keep of 'base', up to here

  if ((ref[0] == '/') && (ref[1] == '/'))          // "//host/path" - keep only "scheme:"
    endP = &authorityP[-2];
  else if (ref[0] == '/')                          // "/path" - keep "scheme://authority"
    endP = pathP;
  else if (ref[0] == '?')                          // "?query" - keep the entire path
    endP = queryP;
  else if (ref[0] == '#')                          // "#fragment" - keep the path and the query
    endP = &queryP[strcspn(queryP, "#")];
  else                                             // Relative path - keep everything up to the last '/' of the path
  {
    endP = queryP;
    while ((endP > pathP) && (endP[-1] != '/'))
      --endP;
  }

  int   baseLen = endP - base;
  int   refLen  = strlen(ref);
  char* urlP    = (char*) corAlloc(kaP, baseLen + refLen + 2);

  if (urlP == NULL)
    return ref;

  memcpy(urlP, base, baseLen);

  if ((endP == pathP) && (ref[0] != '/') && (ref[0] != '?') && (ref[0] != '#'))   // A base without a path
    urlP[baseLen++] = '/';

  memcpy(&urlP[baseLen], ref, refLen + 1);

  //
  // The dot segments, of the path only
  //
  if ((ref[0] != '?') && (ref[0] != '#'))
  {
    char* resultPathP = strstr(urlP, "://");

    resultPathP = &resultPathP[3];
    resultPathP = &resultPathP[strcspn(resultPathP, "/?#")];

    int   pathLen = strcspn(resultPathP, "?#");
    char* restP   = &resultPathP[pathLen];

    memmove(&resultPathP[dotSegmentsRemove(resultPathP, pathLen)], restP, strlen(restP) + 1);
  }

  return urlP;
}
