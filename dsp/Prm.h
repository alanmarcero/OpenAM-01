/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (AM-01) */
/* The SH-01A's patch file (.PRM, from its BACKUP folder): one line a value, "Name<TAB>= value", the chord voices as
 * "AsgnChord 2<TAB>= SW=1,SHIFT=7". Read: lines it does not know are left out, a line it lacks keeps the init
 * sound's value. Written: the SH-01A's 33 lines in its order, so a file read and written comes out byte for byte. */
#pragma once
#include "Params.h"
#include <cstddef>
#include <string>

namespace am
{
/* false: not one line of a patch in it */
bool prmParse(const char *text, size_t len, Program &p);
std::string prmWrite(const Program &p);
} // namespace am
