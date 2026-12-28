//
// FILE            corLdCache.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#ifndef CORLD_CACHE_H
#define CORLD_CACHE_H

#include <stdbool.h>                                 // bool

#include "corAlloc/CorAlloc.h"                        // CorAlloc
#include "corJsonld/CorLdContext.h"                     // CorLdContext



// -----------------------------------------------------------------------------
//
// corLdCacheLookup -
//
extern CorLdContext* corLdCacheLookup(const char* url);



// -----------------------------------------------------------------------------
//
// corLdCacheInsert - add a context, unless one with its id or URL is there already
//
// At most 'maxEntries' (100) contexts that can be downloaded again are kept: past it, the one used the longest time ago goes.
// The core context, and those of kind Hosted and ImplicitlyCreated, exist nowhere else: never evicted, and not counted.
//
extern void corLdCacheInsert(CorLdContext* contextP);



// -----------------------------------------------------------------------------
//
// corLdCacheRemove - detach an entry by id or url (returns it, or NULL).
//
extern CorLdContext* corLdCacheRemove(const char* idOrUrl);



// -----------------------------------------------------------------------------
//
// corLdCacheReapVolatile - drop volatile contexts past expiresAt (returns count).
//
extern int corLdCacheReapVolatile(double now);



// -----------------------------------------------------------------------------
//
// corLdCacheSnapshot - thread-safe snapshot of current cache entries.
//
// Allocates an array of (CorLdContext*) pointers in allocP, in cache insertion
// order (head-first). The CorLdContext objects themselves are not copied —
// callers must not mutate them. Returned pointers remain valid as long as
// the cache does not evict them (LRU eviction is possible if the cache fills
// up during a long response serialization). For short-lived GET handling
// this is not a real concern; if it becomes one, snapshot should deep-copy
// into caller storage.
//
// *arrPP is set to the array; *nP is set to the count. Both are zero on
// empty cache.
//
extern void corLdCacheSnapshot(CorAlloc* allocP, CorLdContext*** arrPP, int* nP);

#endif
