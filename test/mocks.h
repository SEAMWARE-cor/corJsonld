#ifndef CORJSONLD_TEST_MOCKS_H_
#define CORJSONLD_TEST_MOCKS_H_

//
// FILE            mocks.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The functions that a test can replace - see COR_MOCK in corBase/corUnitTest.h. One line each: the makefile reads them.
//
#include <stddef.h>                     // size_t

#include "corAlloc/corAlloc.h"          // CorAlloc
#include "corBase/corUnitTest.h"        // COR_MOCK

COR_MOCK(void*, malloc, (size_t size), (size))
COR_MOCK(char*, corAlloc, (CorAlloc* kaP, unsigned long long size), (kaP, size))

#endif  // CORJSONLD_TEST_MOCKS_H_
