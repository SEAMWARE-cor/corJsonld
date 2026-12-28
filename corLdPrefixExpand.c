//
// FILE            corLdPrefixExpand.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <string.h>                                  // strchr, strncmp, strlen, memcpy

#include "corAlloc/corAlloc.h"                       // corAlloc
#include "corJsonld/CorLdItem.h"                       // CorLdItem
#include "corJsonld/CorLdContext.h"                     // CorLdContext
#include "corJsonld/corLdInit.h"                        // corLdCorePristine
#include "corJsonld/corLdExpand.h"                     // contextItemLookup, KJF_CORE_TERM
#include "corJsonld/corLdTraceLevels.h"                // CorLdTPrefix
#include "corJsonld/corLdPrefixExpand.h"               // Own interface



// -----------------------------------------------------------------------------
//
// corLdNameHashN, contextItemLookupWithCode - internal (corLdExpand.c): a name looked up in several contexts is hashed once
//
extern unsigned int corLdNameHashN(const char* name, int len);
extern CorLdItem*   contextItemLookupWithCode(CorLdContext* contextP, const char* name, unsigned int nameHash);



// -----------------------------------------------------------------------------
//
// prefixExpand - internal, for corLdExpand.c: the name's first colon, and the hash code of what is before it, are known
//
char* prefixExpand(CorLdContext* contextP, const char* name, const char* colonP, unsigned int prefixHash, CorAlloc* kaP)
{
  size_t prefixLen = colonP - name;

  if (prefixLen == 0)      // a colon first is no compact IRI (JSON-LD 1.1 API § 5.2.2, step 6)
    return NULL;

  //
  // Skip real URI schemes: http:, https:, urn:
  //
  if ((prefixLen == 4) && (memcmp(name, "http", 4) == 0))
    return NULL;
  if ((prefixLen == 5) && (memcmp(name, "https", 5) == 0))
    return NULL;
  if ((prefixLen == 3) && (memcmp(name, "urn", 3) == 0))
    return NULL;

  //
  // Skip if suffix starts with "//" (bare scheme)
  //
  if ((colonP[1] == '/') && (colonP[2] == '/'))
    return NULL;

  //
  // Extract the prefix, into a local buffer if it fits
  //
  char  prefixBuf[256];
  char* prefix = (prefixLen < sizeof(prefixBuf)) ? prefixBuf : corAlloc(kaP, prefixLen + 1);

  if (prefix == NULL)
    return NULL;

  memcpy(prefix, name, prefixLen);
  prefix[prefixLen] = 0;

  const char* suffix      = colonP + 1;
  CorLdItem*  prefixItemP = contextItemLookupWithCode(contextP, prefix, prefixHash);

  if ((prefixItemP == NULL) || (prefixItemP->id == NULL))   // a decoupled term is no prefix
    return NULL;

  //
  // The prefix's IRI - but NOT straight off prefixItemP->id for a term of the core context.
  //
  // coreContextRewriteToShort flattens every core item's id to its name, so the
  // core prefix `ngsi-ld` does not hold "https://uri.etsi.org/ngsi-ld/" - it
  // holds "ngsi-ld". The pristine core context (corLdCorePristine) has the real ids.
  //
  // And a core term is a prefix only if its IRI ends as a prefix does (JSON-LD 1.1 § 4.1.5: the core is @version 1.1):
  // ngsi-ld and geojson. "status:x" is no core term's IRI with an 'x' glued to it.
  //
  const char* prefixIri = prefixItemP->id;

  if ((prefixItemP->flags & KJF_CORE_TERM) != 0)
  {
    CorLdItem* cleanP = contextItemLookupWithCode(corLdCorePristine(), prefix, prefixHash);

    if (cleanP == NULL)
      return NULL;

    prefixIri = cleanP->id;

    const char last = prefixIri[strlen(prefixIri) - 1];

    if ((last != '/') && (last != '#') && (last != ':'))
      return NULL;
  }

  if (prefixIri[0] == '@')                                 // an alias of a keyword is no prefix
    return NULL;

  //
  // Build expanded: prefix IRI + suffix
  //
  int idLen     = strlen(prefixIri);
  int suffixLen = strlen(suffix);
  char* result  = (char*) corAlloc(kaP, idLen + suffixLen + 1);

  if (result == NULL)
    return NULL;

  memcpy(result, prefixIri, idLen);
  memcpy(result + idLen, suffix, suffixLen + 1);

  return result;
}



// -----------------------------------------------------------------------------
//
// corLdPrefixExpand -
//
char* corLdPrefixExpand(CorLdContext* contextP, const char* name, CorAlloc* kaP)
{
  if (contextP == NULL || name == NULL)
    return NULL;

  const char* colonP = strchr(name, ':');

  return (colonP != NULL) ? prefixExpand(contextP, name, colonP, corLdNameHashN(name, colonP - name), kaP) : NULL;
}
