#include "Instrument.hpp"
#include "Phrases.hpp"
#include "SoundBank.hpp"

#include <numbers>

namespace massa {
namespace {

constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr float roomTimes[] {.0297f, .0371f, .0411f, .0437f, .0313f, .0343f, .0397f, .0461f};

float blep(float phase, float increment) {
    if (phase < increment) {
        const float t = phase / increment;
        return t + t - t * t - 1;
    }
    if (phase > 1 - increment) {
        const float t = (phase - 1) / increment;
        return t * t + t + t + 1;
    }
    return 0;
}

float wavesquare(float phase, float width, float increment) {
    float edge = phase - width;
    if (edge < 0) edge += 1;
    return (phase < width ? 1.f : -1.f) + blep(phase, increment) - blep(edge, increment);
}

float filter(float input, float g, float damping, float& integrator1, float& integrator2) {
    const float band = (integrator1 + g * (input - integrator2)) / (1 + g * (g + damping));
    const float low = integrator2 + g * band;
    integrator1 = 2 * band - integrator1;
    integrator2 = 2 * low - integrator2;
    return low;
}

Notes chordFor(int trigger, float strength, int key, int set) {
    const int pitchClass = trigger % 12;
    const int transpose = trigger - pitchClass - 60 + key;
    Notes notes;
    for (int pitch : chordSets[set].notes[pitchClass]) if (pitch != 0) notes.add(pitch + transpose, strength);
    return notes;
}

} // namespace

void Notes::add(int note, float strength) {
    while (note > 127) note -= 12;
    while (note < 0) note += 12;
    int at = 0;
    while (at < count && pitch[at] < note) ++at;
    if (at < count && pitch[at] == note) return;
    if (count == static_cast<int>(pitch.size())) return;
    for (int i = count++; i > at; --i) {
        pitch[i] = pitch[i - 1];
        velocity[i] = velocity[i - 1];
    }
    pitch[at] = note;
    velocity[at] = strength;
}

void Instrument::DelayLine::prepare(std::size_t size) {
    buffer.assign(size, 0);
    write = 0;
}

void Instrument::DelayLine::reset() {
    std::fill(buffer.begin(), buffer.end(), 0);
    write = 0;
}

float Instrument::DelayLine::read(float samples) const {
    if (buffer.empty()) return 0;
    const auto whole = static_cast<std::size_t>(samples);
    const auto a = (write + buffer.size() - whole) % buffer.size();
    const auto b = a == 0 ? buffer.size() - 1 : a - 1;
    return std::lerp(buffer[a], buffer[b], samples - static_cast<float>(whole));
}

void Instrument::DelayLine::push(float sample) {
    if (buffer.empty()) return;
    buffer[write] = sample;
    if (++write == buffer.size()) write = 0;
}

void Instrument::prepare(double rate) {
    sampleRate = std::clamp(rate, 8000.0, 384000.0);
    for (auto& line : chorusLines) line.prepare(static_cast<std::size_t>(sampleRate * .030) + 2);
    for (auto& line : echoLines) line.prepare(static_cast<std::size_t>(sampleRate * 2.3) + 2);
    for (std::size_t i = 0; i < roomLines.size(); ++i)
        roomLines[i].prepare(static_cast<std::size_t>(sampleRate * roomTimes[i]) + 3);
    reset();
}

void Instrument::reset() {
    voices = {};
    held = {};
    strengths = {};
    latched = {};
    current = {};
    order = 0;
    heldCount = 0;
    previewKey = phraseStage = -1;
    phraseTick = -1;
    dirty = restart = true;
    phraseBeat = 0;
    echoTime = static_cast<float>(sampleRate * .375);
    chorusPhase = tonePhase = heldModulation = 0;
    roomDamping.fill(0);
    for (auto& line : chorusLines) line.reset();
    for (auto& line : echoLines) line.reset();
    for (auto& line : roomLines) line.reset();
    for (int i = Cutoff; i <= Level; ++i) controls[i - Cutoff] = targets[i - Cutoff] = static_cast<float>(values[i]);
}

void Instrument::parameter(int id, double value) {
    value = clean(id, value);
    if (value == values[id]) return;
    values[id] = value;
    if (id >= Cutoff && id <= Level) {
        targets[id - Cutoff] = static_cast<float>(value);
        return;
    }
    if (id == Chord || (id == Hold && value == 0)) latched = {};
    dirty = true;
    if (id == StyleOn || id == Set || id == Key || id == Patch
            || (values[StyleOn] > 0 && (id == Style || id == Variation))) restart = true;
}

void Instrument::midi(int channel, int pitch, float velocity, bool on) {
    if (channel < 0 || channel >= 16 || pitch < 0 || pitch >= 128) return;
    auto& serial = held[channel][pitch];
    if (on && velocity > 0) {
        if (heldCount == 0) latched = {};
        if (serial == 0) ++heldCount;
        serial = ++order;
        strengths[channel][pitch] = std::clamp(velocity, 0.f, 1.f);
        if (values[Chord] > 0 || values[StyleOn] > 0) restart = true;
    } else if (serial != 0) {
        serial = 0;
        --heldCount;
    } else {
        return;
    }
    dirty = true;
}

void Instrument::preview(int pitch) {
    if (pitch == previewKey) return;
    if (pitch >= 0) restart = true;
    previewKey = pitch;
    dirty = true;
}

Notes Instrument::source() const {
    const bool chordMode = values[Chord] > 0;
    const int transpose = plain(Key, values[Key]) + specs[Key].first;
    const auto chordOrNote = [&](int pitch, float velocity) {
        if (chordMode) return chordFor(pitch, velocity, transpose, plain(Set, values[Set]));
        Notes result;
        result.add(pitch + transpose, velocity);
        return result;
    };
    if (previewKey >= 0) return chordOrNote(previewKey, .82f);

    Notes notes;
    if (heldCount != 0) {
        std::uint64_t latest = 0;
        int trigger = 0;
        float velocity = 0;
        for (std::size_t channel = 0; channel < held.size(); ++channel) {
            for (std::size_t pitch = 0; pitch < held[channel].size(); ++pitch) {
                const auto serial = held[channel][pitch];
                if (serial == 0) continue;
                if (!chordMode) notes.add(static_cast<int>(pitch) + transpose, strengths[channel][pitch]);
                if (serial > latest) {
                    latest = serial;
                    trigger = static_cast<int>(pitch);
                    velocity = strengths[channel][pitch];
                }
            }
        }
        return chordMode ? chordOrNote(trigger, velocity) : notes;
    }
    if (values[Hold] > 0 && latched.count != 0) return latched;
    return notes;
}

void Instrument::apply(const Notes& notes, bool retrigger, const NoteOutput& output) {
    for (auto& voice : voices) {
        if (!voice.gate) continue;
        const auto end = notes.pitch.begin() + notes.count;
        if (!retrigger && std::find(notes.pitch.begin(), end, voice.key) != end) continue;
        if (output.send) output.send(output.context, voice.key, 0, voice.noteId, false);
        voice.gate = false;
    }
    for (int n = 0; n < notes.count; ++n) {
        const int key = notes.pitch[n];
        if (std::any_of(voices.begin(), voices.end(), [&](const Voice& v) { return v.gate && v.key == key; })) continue;
        auto candidate = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
            if (a.gate != b.gate) return !a.gate;
            return a.amp < b.amp;
        });
        auto& voice = *candidate;
        if (voice.gate && output.send) output.send(output.context, voice.key, 0, voice.noteId, false);
        const auto& tone = tones[plain(Patch, values[Patch])];
        const float previousIncrement = voice.increment;
        voice = {};
        voice.key = key;
        voice.gate = true;
        voice.velocity = notes.velocity[n];
        voice.noteId = outputId;
        outputId = (outputId + 1) % 1000000;
        voice.targetIncrement = std::min(.45f, 440.f * std::exp2((key - 69 + 12 * tone.octave) / 12.f)
            / static_cast<float>(sampleRate));
        voice.increment = tone.glide > 0 && previousIncrement > 0 ? previousIncrement : voice.targetIncrement;
        if (output.send) output.send(output.context, key, voice.velocity, voice.noteId, true);
    }
}

Stereo Instrument::render(double bpm, const NoteOutput& output) {
    const bool bypassed = values[Bypass] > 0;
    const bool phrasing = values[StyleOn] > 0;
    if (dirty) {
        auto notes = source();
        if (values[Hold] > 0 && (heldCount > 0 || previewKey >= 0)) latched = notes;
        if (bypassed) notes = {};
        const auto samePitches = notes.count == current.count && notes.pitch == current.pitch;
        if (!phrasing || notes.count == 0) apply(notes, restart && !phrasing, output);
        if (!samePitches || restart) {
            if (current.count == 0) tonePhase = 0;
            phraseBeat = 0;
            phraseTick = -1;
            phraseStage = -1;
        }
        current = notes;
        dirty = restart = false;
    }
    if (phrasing && current.count > 0) playPhrase(bpm, output);
    const auto sample = sound(bpm);
    return bypassed ? Stereo {} : sample;
}

void Instrument::playPhrase(double bpm, const NoteOutput& output) {
    const int style = plain(Style, values[Style]) + 1;
    const int variation = plain(Variation, values[Variation]);
    const bool triplet = style <= 3 && variation >= 6;
    constexpr double lengths[] {8, 4, 2, 1, .5, .25};
    double period = style == 1 ? .5 : style == 3 ? lengths[variation % 6] : .25;
    if (triplet) period *= 2.0 / 3.0;
    const double swing = triplet || period >= 1 ? 0 : values[Swing] * .32;
    const auto pair = static_cast<long long>(phraseBeat / (2 * period));
    const double inPair = phraseBeat - pair * 2 * period;
    const bool odd = inPair >= period * (1 + swing);
    const auto tick = pair * 2 + odd;
    const double start = odd ? period * (1 + swing) : 0;
    const double fraction = (inPair - start) / (period * (odd ? 1 - swing : 1 + swing));
    phraseBeat += bpm / (60 * sampleRate);

    auto onset = tick;
    double sinceOnset = fraction;
    double gate = style <= 2 ? .80 : .97;
    if (style >= 4) {
        std::string_view rhythm;
        switch (style) {
            case 4: rhythm = beatA[variation]; break;
            case 5: rhythm = beatB[variation]; break;
            case 6: case 8: rhythm = simplePhrases[variation]; break;
            default: rhythm = rhythmicPhrases[variation]; break;
        }
        const auto size = static_cast<long long>(rhythm.size());
        auto position = static_cast<std::size_t>(tick % size);
        while (position > 0 && rhythm[position] == '-') {
            --position;
            --onset;
            sinceOnset += 1;
        }
        gate = rhythm[position] == 'x' ? (style <= 5 ? .96 : .84) : 0;
        if (gate > 0) {
            for (auto next = position + 1; next < rhythm.size() && rhythm[next] == '-'; ++next) gate += 1;
        }
    }

    const int count = current.count;
    int stage = sinceOnset < gate ? (style <= 2 ? 1 : count) : 0;
    if (style >= 8 && stage > 0) {
        const double elapsed = sinceOnset * period * 60 / bpm;
        const double spacing = (style == 8 ? .011 : .017) + (variation % 4) * .0025;
        stage = std::min(count, 1 + static_cast<int>(elapsed / spacing));
    }
    if (onset == phraseTick && stage == phraseStage) return;

    Notes notes;
    if (stage > 0 && style <= 2) {
        const int order = variation % 6;
        const bool twoOctaves = order == 3 || order == 4 || order == 5;
        const int size = count * (twoOctaves ? 2 : 1);
        int position = static_cast<int>(tick % size);
        if (order == 1 || order == 4) {
            const int cycle = std::max(1, 2 * size - 2);
            const int bounce = static_cast<int>(tick % cycle);
            position = std::min(bounce, cycle - bounce);
        } else if (order == 2 || order == 3) {
            position = size - 1 - position;
        }
        const int index = position % count;
        notes.add(current.pitch[index] + 12 * (position / count), current.velocity[index]);
    } else if (stage > 0) {
        const bool descending = style == 9 && ((onset + variation) / 2) % 2 != 0;
        const float accent = (style == 7 || style == 9) && onset % 4 != 0 ? .78f : 1;
        for (int i = 0; i < stage; ++i) {
            const int index = descending ? count - i - 1 : i;
            notes.add(current.pitch[index], current.velocity[index] * accent);
        }
    }
    apply(notes, onset != phraseTick, output);
    phraseTick = onset;
    phraseStage = stage;
}

Stereo Instrument::sound(double bpm) {
    const float rate = static_cast<float>(sampleRate);
    const auto& tone = tones[plain(Patch, values[Patch])];
    for (std::size_t i = 0; i < controls.size(); ++i) controls[i] += (targets[i] - controls[i]) * (.018f * 48000 / rate);
    const auto value = [&](int id) { return controls[id - Cutoff]; };
    const float attack = std::min(1.f, 4.f / (tone.attack * rate));
    const float timeScale = std::exp2(4 * (value(Decay) - .5f));
    const float release = std::min(1.f, 2.3f / (tone.release * timeScale * rate));
    const float decay = std::min(1.f, 2.3f / (tone.decay * timeScale * rate));
    const float resonance = std::clamp(tone.resonance + (value(Resonance) - .17f) * 1.1f, 0.f, 1.f);
    const float damping = tone.trackedNoise ? .025f + .065f * (1 - resonance) : 1.37f - 1.23f * resonance;
    const bool updateFilter = (controlTick++ & 7) == 0;
    const float frequency = updateFilter ? tone.cutoff * std::exp2(7.f * (value(Cutoff) - .66f)) : 0;
    noiseState ^= noiseState << 13;
    noiseState ^= noiseState >> 17;
    noiseState ^= noiseState << 5;
    const float noise = static_cast<float>(noiseState >> 8) * (2.f / 16777215.f) - 1.f;
    tonePhase += tone.lfoHz * static_cast<float>(bpm * .01) / rate;
    if (tonePhase >= 1) {
        tonePhase -= 1;
        heldModulation = noise;
    }
    const float modulation = tone.sampleHold ? heldModulation : tone.lfoHz > 0 ? std::sin(tau * tonePhase) : 0;
    float dry = 0;
    for (auto& voice : voices) {
        if (voice.key < 0) continue;
        if (voice.gate && voice.attacking) {
            voice.amp += (1 - voice.amp) * attack;
            voice.contour += (1 - voice.contour) * attack;
            if (voice.amp >= .975f) voice.attacking = false;
        } else if (voice.gate) {
            voice.amp += (tone.sustain - voice.amp) * decay;
            voice.contour *= 1.f - decay;
        } else {
            voice.amp *= 1.f - release;
            voice.contour *= 1.f - decay;
            if (voice.amp < .00004f) {
                voice.key = -1;
                continue;
            }
        }
        voice.age += 1.f / rate;
        const float onset = tone.lfoDelay > 0 ? std::clamp((voice.age - tone.lfoDelay) * 10, 0.f, 1.f) : 1.f;
        const float motion = modulation * onset;
        const float width = std::clamp(tone.width + tone.pwm * motion, .08f, .92f);
        if (tone.glide > 0) voice.increment += (voice.targetIncrement - voice.increment) * (3.f / (tone.glide * rate));
        const float phase = voice.phase;
        const float subPhase = voice.subPhase;
        const float increment = tone.vibrato > 0 ? std::min(.45f, voice.increment * std::exp2(tone.vibrato * motion / 12))
            : voice.increment;
        const float saw = 2 * phase - 1 - blep(phase, increment);
        const float pulse = wavesquare(phase, width, increment);
        const float sub = wavesquare(subPhase, .5f, increment * .5f);
        voice.phase += increment;
        voice.subPhase += increment * .5f;
        if (voice.phase >= 1) voice.phase -= 1;
        if (voice.subPhase >= 1) voice.subPhase -= 1;
        float mix = saw * tone.saw + pulse * tone.pulse + sub * tone.sub + noise * tone.noise;
        if (tone.ring) mix *= .15f + .85f * modulation;
        if (tone.trackedNoise || updateFilter || voice.filterCoefficient == 0) {
            const float cutoff = tone.trackedNoise ? voice.increment * rate * std::exp2(tone.sweep * motion)
                : (updateFilter ? frequency : tone.cutoff)
                    * std::exp2(tone.sweep * motion + 2.5f * value(Envelope) * voice.contour);
            voice.filterCoefficient = std::tan(std::numbers::pi_v<float> * std::clamp(cutoff / rate, .0001f, .21f));
        }
        const float g = voice.filterCoefficient;
        const float low = filter(mix, g, damping, voice.band1, voice.low1);
        dry += filter(low, g, 1.35f, voice.band2, voice.low2) * voice.amp * voice.velocity;
    }
    dry = std::tanh(dry * .24f);
    constexpr float chorusRates[] {.54f, .543f, .879f, 7.57f};
    chorusPhase += chorusRates[tone.chorusMode] / rate;
    if (chorusPhase >= 1) chorusPhase -= 1;
    const float movement = (tone.chorusMode == 3 ? .65f : 2.7f) * std::sin(tau * chorusPhase);
    const float leftChorus = chorusLines[0].read(rate * (.009f + .001f * movement));
    const float rightChorus = chorusLines[1].read(rate * (.011f - .001f * movement));
    chorusLines[0].push(dry);
    chorusLines[1].push(dry);
    const float wetChorus = tone.chorusMode == 0 ? std::max(0.f, value(Chorus) - .42f) * .76f
        : value(Chorus) * (tone.chorusMode == 1 ? .70f : .89f);
    const float left = dry * (1 - wetChorus * .55f) + leftChorus * wetChorus;
    const float right = dry * (1 - wetChorus * .55f) + rightChorus * wetChorus;

    const float delayTarget = rate * static_cast<float>(45.0 / bpm);
    echoTime += (delayTarget - echoTime) * (.0008f * 48000 / rate);
    const float delayL = echoLines[0].read(echoTime);
    const float delayR = echoLines[1].read(echoTime * 1.166667f);
    echoLines[0].push(left + .33f * delayR);
    echoLines[1].push(right + .33f * delayL);
    const float echoL = left + value(Delay) * .62f * delayL;
    const float echoR = right + value(Delay) * .62f * delayR;

    float roomL = 0, roomR = 0;
    for (std::size_t i = 0; i < roomLines.size(); ++i) {
        const float reflection = roomLines[i].read(rate * roomTimes[i]);
        roomDamping[i] += (.21f * 48000 / rate) * (reflection - roomDamping[i]);
        roomLines[i].push((i < 4 ? echoL : echoR) + roomDamping[i] * .76f);
        if (i < 4) roomL += reflection;
        else roomR += reflection;
    }
    const float wetRoom = value(Reverb) * .085f;
    const float gain = value(Level) * 1.15f;
    return {std::tanh(gain * (echoL + wetRoom * roomL)), std::tanh(gain * (echoR + wetRoom * roomR))};
}

} // namespace massa
