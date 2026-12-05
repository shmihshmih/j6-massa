#pragma once

#include "ChordSets.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace massa {

enum Param {
    Patch, Set, Key, Chord, Hold, Style, Variation, Swing,
    Cutoff, Resonance, Envelope, Decay, Chorus, Delay, Reverb, Level,
    Bypass, StyleOn, ParamCount
};

struct ParamSpec {
    unsigned vstId;
    const wchar_t* name;
    int steps;
    double initial;
    int first = 0;
};

inline constexpr std::array<ParamSpec, ParamCount> specs {{
    {0, L"Sound", 63, 0, 1}, {1, L"Genre", 99, 0, 1},
    {2, L"Key", 24, .5, -12}, {3, L"Chord", 1, 1}, {4, L"Hold", 1, 0},
    {5, L"Style", 8, 0, 1}, {6, L"Variation", 11, 0, 1}, {7, L"Swing", 0, 0},
    {10, L"Cutoff", 0, .66}, {11, L"Resonance", 0, .17},
    {12, L"Filter Env", 0, .42}, {13, L"Decay", 0, .50}, {14, L"Chorus", 0, .42},
    {15, L"Delay", 0, .13}, {16, L"Reverb", 0, .18}, {17, L"Output", 0, .72},
    {18, L"Bypass", 1, 0}, {84, L"Style On", 1, 0}
}};

inline constexpr auto vstParameterIndices = [] {
    std::array<int, specs.back().vstId + 1> map {};
    map.fill(-1);
    for (int index = 0; index < ParamCount; ++index) map[specs[index].vstId] = index;
    return map;
}();

inline int parameterIndex(unsigned vstId) {
    return vstId < vstParameterIndices.size() ? vstParameterIndices[vstId] : -1;
}

inline constexpr const wchar_t* noteNames[] {
    L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
};
inline constexpr const wchar_t* styleNames[] {
    L"8th Arpeggio", L"16th Arpeggio", L"Note Length", L"Beat A", L"Beat B",
    L"Chord Simple", L"Chord Rhythmic", L"Strum Simple", L"Strum Rhythmic"
};

inline int divisions(int id) { return specs[id].steps; }

inline double clean(int id, double value) {
    value = std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
    const int steps = divisions(id);
    return steps > 0 ? std::round(value * steps) / steps : value;
}

// Discrete selections are zero based inside the synth.
inline int plain(int id, double value) {
    return static_cast<int>(std::lround(value * divisions(id)));
}

inline double normalized(int id, int index) {
    return index / static_cast<double>(divisions(id));
}

using Values = std::array<double, ParamCount>;

inline Values defaults() {
    Values result {};
    for (int id = 0; id < ParamCount; ++id) result[id] = specs[id].initial;
    return result;
}

inline std::wstring numberText(int value, unsigned digits = 2) {
    auto label = std::to_wstring(value);
    if (label.size() < digits) label.insert(0, digits - label.size(), L'0');
    return label;
}

inline std::wstring valueText(int id, double valueNormalized) {
    const int index = plain(id, valueNormalized);
    const int value = index + specs[id].first;
    if (id == Patch) return std::to_wstring(index / 8 + 1) + L"-" + std::to_wstring(index % 8 + 1);
    if (id == Set) return numberText(value, 3) + L"  " + chordSets[index].genre;
    if (id == Key) return (value > 0 ? L"+" : L"") + std::to_wstring(value);
    if (id == Style) return std::to_wstring(value) + L"  " + styleNames[index];
    if (id == Variation) return numberText(value);
    if (divisions(id) == 1) return value == 0 ? L"Off" : L"On";
    return std::to_wstring(static_cast<int>(std::lround(valueNormalized * 100))) + L"%";
}

} // namespace massa
