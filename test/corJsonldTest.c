//
// FILE            corJsonldTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJsonld/corJsonld.h"        // corJsonldVersion, CORJSONLD_VERSION


COR_TEST(version)
{
  COR_CHECK_STR(corJsonldVersion, CORJSONLD_VERSION);
}
