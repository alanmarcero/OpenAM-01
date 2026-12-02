/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
/* PANEL COLOUR, as the user's own unit: one choice for every instance, kept beside the window size, never with a
 * project. */
#include <juce_core/juce_core.h>

namespace panelcolour
{
/* (amui::col::faces holds their colours in this order) */
inline const juce::StringArray NAMES{"GREY", "RED", "BLUE"};

inline juce::File file(const juce::String &plugin)
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(plugin).getChildFile("colour.txt");
}
/* the colour chosen last in any instance (its place in NAMES), or grey */
inline int saved(const juce::String &plugin) { return juce::jmax(0, NAMES.indexOf(file(plugin).loadFileAsString().trim())); }
inline void save(const juce::String &plugin, int colour)
{
    auto f = file(plugin);
    f.getParentDirectory().createDirectory();
    f.replaceWithText(NAMES[colour]);
}
} // namespace panelcolour
