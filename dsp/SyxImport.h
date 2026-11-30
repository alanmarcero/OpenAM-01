/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5) */
/* LOAD SYX: a Take 5's program dumps (a .syx file: one program, a bank, a whole set) into FAKE5 programs. FAKE5 ships
 * none of the Take 5's own sounds; this reads the ones its owner has. */
#pragma once
#include "Params.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace f5
{
/* every Take 5 program dump (F0 01 35 02 / 03 ...) in the bytes, in order; none: empty */
std::vector<Program> importTake5Syx(const uint8_t *data, size_t size);

/* SAVE SYX: a FAKE5 program as a Take 5 program dump, the other way round. program < 0: an edit buffer dump
 * (F0 01 35 03: the Take 5 plays it, nothing in its memory is overwritten until WRITE is pressed there); else a
 * program dump into bank (0..15) / program (0..15) of the Take 5's memory. What the Take 5 has no place for is left
 * out: FAKE5's own extras (chord memory, the envelopes' delay, a 6th to 10th note on a step, Vintage and LFO ALL FREQ
 * as mod destinations). The bytes whose meaning is not known stay 0. */
std::vector<uint8_t> exportTake5Syx(const Program &p, int bank = -1, int program = -1);

/* the hardware link (swtd-hw/): a Take 5 program's unpacked bytes and FAKE5's program, both ways. To the bytes over
 * base (a dump that came from the Take 5): what FAKE5 does not know of the sound stays as it was there. */
bool take5FromRaw(const std::vector<uint8_t> &raw, Program &out);
std::vector<uint8_t> take5ToRaw(const Program &p, const std::vector<uint8_t> *base = nullptr);
} // namespace f5
