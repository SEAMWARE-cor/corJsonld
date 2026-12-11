//
// FILE            corLdContextParse.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#ifndef CORLD_CONTEXT_PARSE_H
#define CORLD_CONTEXT_PARSE_H

#include "corAlloc/CorAlloc.h"                       // CorAlloc
#include "corTree/CorNode.h"                         // CorNode
#include "corJsonld/CorLdContext.h"                     // CorLdContext



// -----------------------------------------------------------------------------
//
// corLdIriHash - the hash code of an IRI in a context's valueHT
//
extern unsigned int corLdIriHash(const char* iri);



// -----------------------------------------------------------------------------
//
// corLdContextFromTree -
//
extern CorLdContext* corLdContextFromTree(CorNode* contextNode, CorAlloc* kaP, const char* baseUrl);



// -----------------------------------------------------------------------------
//
// corLdContextFromObject -
//
extern CorLdContext* corLdContextFromObject(CorNode* objectNode, CorAlloc* kaP, const char* url);

#endif
