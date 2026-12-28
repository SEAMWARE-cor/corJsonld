//
// FILE            corLdCompact.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                 // bool, true, false
#include <string.h>                                  // strncmp, strchr, strlen

#include "corAlloc/corAlloc.h"                       // corAlloc
#include "corHash/corHash.h"                         // corHashItemLookupWithCode, CorHashListItem
#include "corJsonld/corLdContextParse.h"               // corLdIriHash
#include "corJsonld/CorLdItem.h"                       // CorLdItem
#include "corJsonld/CorLdContext.h"                     // CorLdContext
#include "corJsonld/corLdTraceLevels.h"                // CorLdTCompact
#include "corJsonld/corLdExpand.h"                     // corLdAlreadyExpanded, contextItemLookup
#include "corJsonld/corLdPrefixExpand.h"               // corLdPrefixExpand
#include "corJsonld/corLdInit.h"                       // corLdCoreContext, corLdCorePristine, corLdCorePrefixes, corLdCoreVocab
#include "corJsonld/corLdCompact.h"                    // Own interface



// -----------------------------------------------------------------------------
//
// corLdNameHash, contextItemLookupWithCode - internal (corLdContextParse.c, corLdExpand.c): a name looked up in several
// contexts is hashed once
//
extern unsigned int corLdNameHash(const char* name);
extern CorLdItem*   contextItemLookupWithCode(CorLdContext* contextP, const char* name, unsigned int nameHash);



// -----------------------------------------------------------------------------
//
// contextReverseLookup - lookup by IRI in valueHT (handles arrays)
//
static CorLdItem* contextReverseLookup(CorLdContext* contextP, const char* iri, unsigned int iriHash)
{
  if (contextP == NULL)
    return NULL;

  if (contextP->ignored == true)
    return NULL;

  if (contextP->isArray == true)
  {
    for (int ix = contextP->contexts - 1; ix >= 0; ix--)
    {
      CorLdItem* itemP = contextReverseLookup(contextP->contextV[ix], iri, iriHash);

      if (itemP == NULL)
        continue;

      //
      // A later context that defines the same name has redefined it: the name means another IRI, or none. (No need to ask
      // the core context: a context's valueHT has no name that the core defines.)
      //
      bool redefined = false;

      for (int jx = ix + 1; (jx < contextP->contexts) && (redefined == false); jx++)
      {
        CorLdContext* laterP = contextP->contextV[jx];

        if ((laterP->ignored == false) && (laterP != corLdCoreContext()))
          redefined = (contextItemLookup(laterP, itemP->name) != NULL);
      }

      if (redefined == false)
        return itemP;
    }

    return NULL;
  }

  return (CorLdItem*) corHashItemLookupWithCode(contextP->valueHT, iri, iriHash);
}



// -----------------------------------------------------------------------------
//
// vocabStrip - the name an IRI of the core @vocab has without it, or NULL
//
//   *shadowedP = false, return non-NULL   → safe to use the bare name
//   *shadowedP = true,  return NULL       → the bare name means something else; emit
//                                           compact-IRI form instead
//   *shadowedP = false, return NULL       → @vocab doesn't match, or is all there is
//                                           (leave as full IRI)
//
// The name means something else if it expands to another IRI than the one it comes from: it is a term of the user context
// (with another IRI, or none) or of the core, a keyword, an IRI itself, or a compact IRI with a prefix that exists.
//
// The shadow distinction matters: only the second case should fall through
// to compact-IRI emission; the third case must keep the full IRI verbatim
// so well-known canonical forms (e.g. ngsi-ld error-type URIs) aren't
// re-shaped on the wire.
//
static const char* vocabStrip(CorLdContext* contextP, const char* iri, bool* shadowedP, CorAlloc* kaP)
{
  if ((corLdCoreVocab == NULL) || (strncmp(iri, corLdCoreVocab, corLdCoreVocabLen) != 0) || (iri[corLdCoreVocabLen] == 0))
    return NULL;

  const char*   stripped = &iri[corLdCoreVocabLen];
  unsigned int  nameHash = corLdNameHash(stripped);
  CorLdContext* coreP    = corLdCoreContext();

  *shadowedP = true;

  if (contextP != coreP)
  {
    CorLdItem* itemP = contextItemLookupWithCode(contextP, stripped, nameHash);

    if ((itemP != NULL) && ((itemP->id == NULL) || (strcmp(itemP->id, iri) != 0)))
      return NULL;
  }

  if ((contextItemLookupWithCode(coreP, stripped, nameHash) != NULL) || (corLdAlreadyExpanded(stripped) == true))
    return NULL;

  if ((strchr(stripped, ':') != NULL) &&
      ((corLdPrefixExpand(contextP, stripped, kaP) != NULL) || (corLdPrefixExpand(coreP, stripped, kaP) != NULL)))
    return NULL;

  *shadowedP = false;
  return stripped;
}



// -----------------------------------------------------------------------------
//
// prefixUsable - does <name>:<suffix> expand to the IRI of itemP + suffix?
//
// Not if a later context of 'contextP' redefines the name, nor if the name with a colon after it reads as something else:
// the scheme of an IRI, or a shorter prefix.
//
static bool prefixUsable(CorLdContext* contextP, CorLdItem* itemP, const char* suffix)
{
  const char* name = itemP->name;

  if ((suffix[0] == '/') && (suffix[1] == '/'))
    return false;

  if ((name[0] == 0) || (strchr(name, ':') != NULL))
    return false;

  if ((name[0] == 'h' || name[0] == 'u') && ((strcmp(name, "http") == 0) || (strcmp(name, "https") == 0) || (strcmp(name, "urn") == 0)))
    return false;

  return (contextItemLookup(contextP, name) == itemP);
}



// -----------------------------------------------------------------------------
//
// prefixCompactScan -
//
// Find the longest prefix-shaped term (id ending with `/`, `#`, or `:`)
// in the active chain whose id is a prefix of `iri`: *bestPP, and the
// length of its id in *bestLenP. The check applies only
// to non-recursive contexts; isArray walks recursively, longest match
// wins across the entire chain. 'rootP' is the whole chain.
//
static void prefixCompactScan(CorLdContext* rootP, CorLdContext* contextP, const char* iri, CorLdItem** bestPP, int* bestLenP)
{
  if (contextP == NULL || contextP->ignored == true)
    return;

  if (contextP->isArray == true)
  {
    for (int ix = contextP->contexts - 1; ix >= 0; ix--)
      prefixCompactScan(rootP, contextP->contextV[ix], iri, bestPP, bestLenP);
    return;
  }

  CorHashListItem** slotV = contextP->nameHT->array;
  int               slots = contextP->nameHT->arraySize;

  for (int slot = 0; slot < slots; slot++)
  {
    for (CorHashListItem* lP = slotV[slot]; lP != NULL; lP = lP->next)
    {
      CorLdItem* itP = (CorLdItem*) lP->data;

      if (itP->id == NULL)
        continue;

      // Prefix-shaped: must end with /, #, or : (RFC 3986 delimiters
      // that are typically IRI separators). Length > current
      // best to enforce longest-match wins.
      int idLen = strlen(itP->id);

      if (idLen > *bestLenP &&
          (itP->id[idLen - 1] == '/' || itP->id[idLen - 1] == '#' || itP->id[idLen - 1] == ':') &&
          strncmp(iri, itP->id, idLen) == 0 &&
          iri[idLen] != 0 &&
          prefixUsable(rootP, itP, &iri[idLen]) == true)
      {
        *bestPP   = itP;
        *bestLenP = idLen;
      }
    }
  }
}



// -----------------------------------------------------------------------------
//
// prefixCompactBuild - <name>:<what follows the prefix's IRI in iri>
//
static const char* prefixCompactBuild(const char* iri, const char* name, int idLen, CorAlloc* kaP)
{
  const char* suffix = iri + idLen;
  int nameLen   = strlen(name);
  int suffixLen = strlen(suffix);
  char* out = (char*) corAlloc(kaP, nameLen + 1 + suffixLen + 1);

  if (out == NULL)
    return NULL;

  memcpy(out, name, nameLen);
  out[nameLen] = ':';
  memcpy(out + nameLen + 1, suffix, suffixLen + 1);
  return out;
}




// -----------------------------------------------------------------------------
//
// prefixCompact - iri as a compact IRI, with the longest prefix that fits; NULL if none does
//
static const char* prefixCompact(CorLdContext* contextP, const char* iri, bool userOnly, CorAlloc* kaP)
{
  // Phase 1: scan user-context nameHT (not subject to the core-context
  // rewrite — prefix terms there still hold their full IRIs).
  CorLdItem* bestP   = NULL;
  int       bestLen = 0;
  prefixCompactScan(contextP, contextP, iri, &bestP, &bestLen);

  // Phase 2: scan the snapshot of the core context's prefixes. Pick
  // longest-match between user and core combined.
  int          coreN = 0;
  const CorLdCorePrefix* coreV = (userOnly == true) ? NULL : corLdCorePrefixes(&coreN);
  const CorLdCorePrefix* coreBest = NULL;
  for (int i = 0; i < coreN; i++)
  {
    if (coreV[i].idLen > bestLen &&
        strncmp(iri, coreV[i].id, coreV[i].idLen) == 0 &&
        iri[coreV[i].idLen] != 0)
    {
      coreBest = &coreV[i];
      bestLen  = coreV[i].idLen;
      bestP    = NULL;   // core wins
    }
  }

  if (bestP != NULL)
    return prefixCompactBuild(iri, bestP->name, bestLen, kaP);
  if (coreBest != NULL)
    return prefixCompactBuild(iri, coreBest->name, bestLen, kaP);
  return NULL;
}



// -----------------------------------------------------------------------------
//
// corLdCompact -
//
const char* corLdCompact(CorLdContext* contextP, const char* iri, CorAlloc* kaP)
{
  //
  // Step 1: Not a full IRI - return as-is
  //
  if (corLdAlreadyExpanded(iri) == false)
    return iri;

  unsigned int iriHash = corLdIriHash(iri);           // once, for every context's valueHT (one hash function)

  //
  // Step 2: Reverse lookup in user context (exact term match wins —
  // strongest binding the spec gives us)
  //
  CorLdItem* itemP = contextReverseLookup(contextP, iri, iriHash);
  if (itemP != NULL)
    return itemP->name;

  //
  // Step 3: Reverse lookup in the core context (same idea, core fallback)
  //
  // ⚠️ Against the PRISTINE copy, not the working one: that has every id flattened
  // to its own name by coreContextRewriteToShort, and valueCompare dereferences
  // itemP->id at lookup time - an IRI is never equal to a short name.
  //
  itemP = contextReverseLookup(corLdCorePristine(), iri, iriHash);
  if (itemP != NULL)
    return itemP->name;

  //
  // Step 4: @vocab stripping — CORE ONLY. @vocab is core-context-only on
  // expansion (a user-context @vocab is ignored), so stripping a user
  // @vocab here would emit a short name that does NOT expand back to the
  // same IRI — a round-trip corruption. Guarded: record whether the strip
  // was BLOCKED by a shadowing term (vs. just not applicable), so
  // step 5 below only uses the core's prefixes for shadowed cases.
  //
  bool        shadowed = false;
  const char* result   = vocabStrip(contextP, iri, &shadowed, kaP);

  if (result != NULL)
    return result;

  //
  // Step 5: Compact IRI, with a prefix of a USER context - always. An IRI the request's @context expanded
  // through one of its prefixes (`ex:Other` -> http://example.org/types/Other) comes back in that form, as
  // JSON-LD compaction gives it.
  //
  // With a prefix of the core context ONLY when step 4 was blocked by shadowing. Without this guard, it
  // would re-shape core IRIs nobody wrote as compact IRIs (NGSI-LD error type URIs: `ngsi-ld:errors/…`).
  //
  // A compact IRI that is also the name of a user term is that term: not used, unless the term's IRI is this one.
  //
  result = prefixCompact(contextP, iri, shadowed == false, kaP);
  if (result != NULL)
  {
    CorLdItem* termP = contextItemLookup(contextP, result);

    if ((termP == NULL) || ((termP->id != NULL) && (strcmp(termP->id, iri) == 0)))
      return result;
  }

  //
  // Step 6: Return unchanged. Caller (compactForUrl for query strings,
  // or the rendering layer for body emission) will keep the full IRI
  // when nothing safer applies — a verbose but unambiguous wire form.
  //
  return iri;
}
