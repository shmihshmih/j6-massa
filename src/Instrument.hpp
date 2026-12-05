#pragma once

#include "Parameters.hpp"
#include <cstdint>
#include <vector>

namespace massa {

struct Notes {
    std::array<int, 12> pitch {};
    std::array<float, 12> velocity {};
    int count = 0;
    void add(int note, float strength);
};

struct NoteOutput {
    void* context = nullptr;
    void (*send)(void*, int pitch, float velocity, int id, bool on) = nullptr;
};

struct Stereo {
    float left = 0;
    float right = 0;
};

class Instrument {
public:
    void prepare(double rate);
    void reset();
    void parameter(int id, double value);
    void midi(int channel, int pitch, float velocity, bool on);
    void preview(int pitch);
    Stereo render(double bpm, const NoteOutput& output);

private:
    struct Voice {
        int key = -1;
        int noteId = -1;
        bool gate = false, attacking = true;
        float velocity = 0, amp = 0, contour = 0;
        float phase = 0, subPhase = 0, increment = 0, targetIncrement = 0;
        float age = 0, filterCoefficient = 0;
        float low1 = 0, band1 = 0, low2 = 0, band2 = 0;
    };

    struct DelayLine {
        std::vector<float> buffer;
        std::size_t write = 0;
        void prepare(std::size_t size);
        float read(float samples) const;
        void push(float sample);
        void reset();
    };

    Notes source() const;
    void apply(const Notes& notes, bool retrigger, const NoteOutput& output);
    void playPhrase(double bpm, const NoteOutput& output);
    Stereo sound(double bpm);

    Values values = defaults();
    std::array<Voice, 16> voices {};
    std::array<std::array<std::uint64_t, 128>, 16> held {};
    std::array<std::array<float, 128>, 16> strengths {};
    Notes latched, current;
    std::uint64_t order = 0;
    int heldCount = 0, previewKey = -1, outputId = 0;
    long long phraseTick = -1;
    int phraseStage = -1;
    bool dirty = true, restart = true;
    double sampleRate = 48000, phraseBeat = 0;

    std::array<float, Level - Cutoff + 1> targets {}, controls {};
    std::array<DelayLine, 2> chorusLines, echoLines;
    std::array<DelayLine, 8> roomLines;
    std::array<float, 8> roomDamping {};
    float chorusPhase = 0, tonePhase = 0, heldModulation = 0, echoTime = 0;
    std::uint32_t controlTick = 0;
    std::uint32_t noiseState = 3810211u;
};

} // namespace massa
