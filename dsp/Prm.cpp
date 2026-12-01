/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (AM-01) */
#include "Prm.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace am
{
namespace
{
std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

int clampTo(int p, int v) { return v < PARAMS[p].lo ? PARAMS[p].lo : v > PARAMS[p].hi ? PARAMS[p].hi : v; }

/* "SW=1,SHIFT=7" into the chord voice's switch and shift */
void chordLine(const std::string &v, int sw, Program &p)
{
    size_t s = v.find("SW="), t = v.find("SHIFT=");
    if (s != std::string::npos)
        p.p[sw] = (int16_t)clampTo(sw, std::atoi(v.c_str() + s + 3));
    if (t != std::string::npos)
        p.p[sw + 1] = (int16_t)clampTo(sw + 1, std::atoi(v.c_str() + t + 6));
}
} // namespace

bool prmParse(const char *text, size_t len, Program &p)
{
    char keep[NAME_LEN];
    std::memcpy(keep, p.name, NAME_LEN);
    programInit(p);
    std::memcpy(p.name, keep, NAME_LEN);
    int found = 0;
    size_t i = 0;
    while (i < len) {
        size_t e = i;
        while (e < len && text[e] != '\n')
            e++;
        std::string line(text + i, e - i);
        i = e + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        for (int q = 0; q < NPATCH; q++) {
            if (key != PARAMS[q].prm)
                continue;
            if (key.rfind("AsgnChord", 0) == 0)
                chordLine(val, q, p);
            else
                p.p[q] = (int16_t)clampTo(q, std::atoi(val.c_str()));
            found++;
            break;
        }
    }
    return found > 0;
}

std::string prmWrite(const Program &p)
{
    std::string out;
    char line[64];
    for (int q = 0; q < NPATCH; q++) {
        const char *key = PARAMS[q].prm;
        if (std::strncmp(key, "AsgnChord", 9) == 0) {
            if (PARAMS[q].kind == K_SIGNED)
                continue;                            /* (the shift goes on its switch's line) */
            std::snprintf(line, sizeof line, "%s\t= SW=%d,SHIFT=%d\n", key, p.p[q], p.p[q + 1]);
        } else
            std::snprintf(line, sizeof line, "%s\t= %d\n", key, p.p[q]);
        out += line;
    }
    return out;
}
} // namespace am
