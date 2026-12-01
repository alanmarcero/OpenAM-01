/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "Presets.h"
#include "Prm.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace am
{
namespace
{
struct Source {
    const char *name, *prm;
};
const Source SOURCES[] = {
#include "FactoryPatches.inc"
};

std::vector<Program> readAll()
{
    std::vector<Program> all;
    for (const Source &s : SOURCES) {
        Program p;
        std::snprintf(p.name, NAME_LEN, "%s", s.name);
        prmParse(s.prm, std::strlen(s.prm), p);
        all.push_back(p);
    }
    return all;
}
const std::vector<Program> ALL = readAll();
} // namespace

const int NFACTORY = (int)(sizeof SOURCES / sizeof SOURCES[0]);
const Program *const FACTORY = ALL.data();
} // namespace am
