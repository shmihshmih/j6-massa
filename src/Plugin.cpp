#include "Plugin.hpp"
#include "Instrument.hpp"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <cwchar>
#include <new>

namespace massa {
namespace {

using namespace vst;

struct State {
    char tag[4] {'M', 'A', 'S', '2'};
    std::array<float, ParamCount> values {};
};

bool readBytes(IBStream& stream, void* data, int32 size) {
    int32 read = 0;
    return stream.read(data, size, &read) == kResultOk && read == size;
}

bool readState(IBStream* stream, Values& values) {
    char tag[4] {};
    if (!stream || !readBytes(*stream, tag, sizeof(tag))) return false;
    if (std::memcmp(tag, "MAS2", 4) == 0) {
        std::array<float, ParamCount> state {};
        if (!readBytes(*stream, state.data(), sizeof(state))) return false;
        for (int i = 0; i < ParamCount; ++i) values[i] = clean(i, state[i]);
        return true;
    }
    if (std::memcmp(tag, "MAS1", 4) != 0) return false;
    std::array<float, 83> legacy {};
    if (!readBytes(*stream, legacy.data(), sizeof(legacy))) return false;
    const auto indexFrom = [&](int id, int steps) {
        const auto value = std::isfinite(legacy[id]) ? std::clamp(legacy[id], 0.f, 1.f) : 0.f;
        return static_cast<int>(std::lround(steps * value));
    };
    for (int i = 0; i < StyleOn; ++i) values[i] = clean(i, legacy[specs[i].vstId]);
    values[Patch] = normalized(Patch, indexFrom(0, 15));
    values[Key] = normalized(Key, indexFrom(2, 11) + 12);
    const int style = indexFrom(5, 9);
    constexpr int styleMap[] {1, 2, 2, 2, 2, 1, 2, 3, 8, 9};
    constexpr int variationMap[] {1, 1, 3, 2, 5, 2, 6, 6, 1, 1};
    values[StyleOn] = style > 0;
    values[Style] = normalized(Style, styleMap[style] - 1);
    if (style > 0) values[Variation] = normalized(Variation, variationMap[style] - 1);
    return true;
}

class Component final : public IComponent, public IAudioProcessor, public IProcessContextRequirements,
                        public IConnectionPoint {
public:
    Component() {
        const auto initial = defaults();
        for (int id = 0; id < ParamCount; ++id) parameters[id].store(initial[id], std::memory_order_relaxed);
    }

    tresult PLUGIN_API queryInterface(const TUID id, void** result) override {
        if (!result) return kInvalidArgument;
        if (matches(id, FUnknown_iid) || matches(id, IPluginBase_iid) || matches(id, IComponent_iid))
            return expose(this, static_cast<IComponent*>(this), result);
        if (matches(id, IAudioProcessor_iid)) return expose(this, static_cast<IAudioProcessor*>(this), result);
        if (matches(id, IConnectionPoint_iid)) return expose(this, static_cast<IConnectionPoint*>(this), result);
        if (matches(id, IProcessContextRequirements_iid))
            return expose(this, static_cast<IProcessContextRequirements*>(this), result);
        *result = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs; }
    uint32 PLUGIN_API release() override {
        const auto count = --refs;
        if (count == 0) delete this;
        return count;
    }

    tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API terminate() override { return kResultOk; }
    tresult PLUGIN_API connect(IConnectionPoint*) override { return kResultOk; }
    tresult PLUGIN_API disconnect(IConnectionPoint*) override { return kResultOk; }
    tresult PLUGIN_API notify(IMessage* message) override {
        if (!message || !message->getMessageID() || std::strcmp(message->getMessageID(), "massa.preview") != 0)
            return kResultFalse;
        int64 note = -1;
        auto* attributes = message->getAttributes();
        if (!attributes || attributes->getInt("note", note) != kResultOk || note < -1 || note > 127)
            return kInvalidArgument;
        preview.store(static_cast<int>(note), std::memory_order_relaxed);
        return kResultOk;
    }
    tresult PLUGIN_API getControllerClassId(TUID id) override {
        std::memcpy(id, controllerId, sizeof(TUID));
        return kResultOk;
    }
    tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount(MediaType type, BusDirection direction) override {
        if (direction != kInput && direction != kOutput) return 0;
        return (type == kEvent || (type == kAudio && direction == kOutput)) ? 1 : 0;
    }
    tresult PLUGIN_API getBusInfo(MediaType type, BusDirection direction, int32 index, BusInfo& info) override {
        if (index != 0 || getBusCount(type, direction) == 0) return kInvalidArgument;
        info = {};
        info.mediaType = type;
        info.direction = direction;
        info.channelCount = type == kAudio ? 2 : 16;
        info.busType = kMain;
        info.flags = BusInfo::kDefaultActive;
        copyText(info.name, type == kAudio ? L"Stereo Out" : direction == kInput ? L"Notes In" : L"Generated Notes");
        return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus(MediaType type, BusDirection dir, int32 index, TBool state) override {
        if (index != 0 || getBusCount(type, dir) == 0) return kInvalidArgument;
        if (type == kEvent && dir == kOutput) eventOutput = state != 0;
        if (type == kEvent && dir == kInput) eventInput = state != 0;
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement*, int32 inputCount,
                                         SpeakerArrangement* outputs, int32 outputCount) override {
        return inputCount == 0 && outputCount == 1 && outputs && outputs[0] == SpeakerArr::kStereo
            ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection direction, int32 index, SpeakerArrangement& layout) override {
        if (direction != kOutput || index != 0) return kInvalidArgument;
        layout = SpeakerArr::kStereo;
        return kResultOk;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override {
        return size == kSample32 || size == kSample64 ? kResultOk : kResultFalse;
    }
    uint32 PLUGIN_API getLatencySamples() override { return 0; }
    uint32 PLUGIN_API getTailSamples() override { return static_cast<uint32>(sampleRate * 12); }
    uint32 PLUGIN_API getProcessContextRequirements() override {
        return kNeedProjectTimeMusic | kNeedTempo;
    }
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        if (canProcessSampleSize(setup.symbolicSampleSize) != kResultOk || !std::isfinite(setup.sampleRate)
                || setup.sampleRate < 8000 || setup.sampleRate > 384000) return kInvalidArgument;
        sampleRate = setup.sampleRate;
        try {
            instrument.prepare(sampleRate);
        } catch (const std::bad_alloc&) {
            return kOutOfMemory;
        }
        return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool) override { return kResultOk; }
    tresult PLUGIN_API setProcessing(TBool state) override {
        // Defer the reset to the first audio block after activation.
        if (state) needsReset.store(true, std::memory_order_relaxed);
        return kResultOk;
    }

    tresult PLUGIN_API setState(IBStream* stream) override {
        Values state {};
        if (!readState(stream, state)) return kResultFalse;
        revision.fetch_add(1, std::memory_order_seq_cst);
        for (int id = 0; id < ParamCount; ++id) pending[id].store(state[id], std::memory_order_seq_cst);
        revision.fetch_add(1, std::memory_order_seq_cst);
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* stream) override {
        if (!stream) return kInvalidArgument;
        State state;
        const auto stamp = revision.load(std::memory_order_seq_cst);
        const bool waiting = (stamp % 2 == 0) && stamp != applied.load(std::memory_order_acquire);
        for (int id = 0; id < ParamCount; ++id) {
            const auto& value = waiting ? pending[id] : parameters[id];
            state.values[id] = static_cast<float>(value.load(std::memory_order_seq_cst));
        }
        int32 written = 0;
        return stream->write(&state, sizeof(state), &written) == kResultOk && written == sizeof(state)
            ? kResultOk : kResultFalse;
    }

    tresult PLUGIN_API process(ProcessData& data) override {
        return data.symbolicSampleSize == kSample64 ? processBlock<double>(data) : processBlock<float>(data);
    }

private:
    struct Change {
        IParamValueQueue* queue = nullptr;
        int32 count = 0, index = 0, offset = 0;
        double value = 0;
        void advance() {
            while (index < count) {
                if (queue->getPoint(index++, offset, value) == kResultOk) return;
            }
            offset = 0x7FFFFFFF;
        }
    };

    struct Outgoing {
        IEventList* list = nullptr;
        int32 offset = 0;
        double ppq = 0;
        static void note(void* context, int pitch, float velocity, int id, bool on) {
            const auto& output = *static_cast<Outgoing*>(context);
            Event event {};
            event.sampleOffset = output.offset;
            event.ppqPosition = output.ppq;
            if (on) {
                event.type = Event::kNoteOnEvent;
                event.noteOn.pitch = static_cast<int16>(pitch);
                event.noteOn.velocity = velocity;
                event.noteOn.noteId = id;
            } else {
                event.type = Event::kNoteOffEvent;
                event.noteOff.pitch = static_cast<int16>(pitch);
                event.noteOff.noteId = id;
            }
            output.list->addEvent(event);
        }
    };

    void applyState() {
        const auto stamp = revision.load(std::memory_order_seq_cst);
        if (stamp % 2 != 0 || stamp == applied.load(std::memory_order_relaxed)) return;
        Values state {};
        for (int id = 0; id < ParamCount; ++id) state[id] = pending[id].load(std::memory_order_seq_cst);
        if (stamp != revision.load(std::memory_order_seq_cst)) return;
        for (int id = 0; id < ParamCount; ++id) {
            parameters[id].store(state[id], std::memory_order_relaxed);
            instrument.parameter(id, state[id]);
        }
        applied.store(stamp, std::memory_order_release);
    }

    template<typename Sample>
    tresult processBlock(ProcessData& data) {
        applyState();
        if (data.numSamples > 0 && needsReset.exchange(false, std::memory_order_relaxed)) {
            instrument.reset();
        }
        std::array<Change, ParamCount> changes {};
        const auto queues = data.inputParameterChanges;
        if (queues) {
            const auto count = queues->getParameterCount();
            for (int32 i = 0; i < count; ++i) {
                auto* queue = queues->getParameterData(i);
                if (!queue) continue;
                const int parameter = parameterIndex(queue->getParameterId());
                if (parameter < 0) continue;
                auto& change = changes[parameter];
                change = {queue, queue->getPointCount()};
                change.advance();
            }
        }
        const auto set = [&](int id, double value) {
            value = clean(id, value);
            parameters[id].store(value, std::memory_order_relaxed);
            instrument.parameter(id, value);
        };
        if (data.numSamples <= 0) {
            for (int id = 0; id < ParamCount; ++id) {
                auto& change = changes[id];
                if (change.queue && change.count > 0) {
                    int32 offset = 0;
                    double value = 0;
                    if (change.queue->getPoint(change.count - 1, offset, value) == kResultOk) set(id, value);
                }
            }
            return kResultOk;
        }

        std::array<int, ParamCount> active {};
        int activeCount = 0;
        for (int id = 0; id < ParamCount; ++id) {
            if (changes[id].queue && changes[id].offset < data.numSamples) active[activeCount++] = id;
        }
        instrument.preview(preview.load(std::memory_order_relaxed));

        auto* context = data.processContext;
        if (context && (context->state & ProcessContext::kTempoValid) && std::isfinite(context->tempo))
            tempo = std::clamp(context->tempo, 25.0, 400.0);
        const double beatsPerSample = tempo / (60 * sampleRate);
        double ppq = 0;
        if (context) ppq = context->state & ProcessContext::kProjectTimeMusicValid
            ? context->projectTimeMusic : context->projectTimeSamples * beatsPerSample;

        auto* input = eventInput ? data.inputEvents : nullptr;
        const int32 count = input ? input->getEventCount() : 0;
        int32 index = 0;
        Event event {};
        const auto nextEvent = [&] {
            while (index < count) {
                if (input->getEvent(index++, event) == kResultOk) return;
            }
            event.sampleOffset = data.numSamples;
        };
        nextEvent();

        Outgoing outgoing {eventOutput ? data.outputEvents : nullptr};
        const NoteOutput notes {&outgoing, outgoing.list ? &Outgoing::note : nullptr};
        AudioBusBuffers* bus = data.numOutputs > 0 && data.outputs ? &data.outputs[0] : nullptr;
        Sample** outputs = nullptr;
        if (bus) {
            if constexpr (std::is_same_v<Sample, float>) outputs = bus->channelBuffers32;
            else outputs = bus->channelBuffers64;
        }
        uint64 silent = 3;
        for (int32 offset = 0; offset < data.numSamples; ++offset) {
            for (int slot = 0; slot < activeCount;) {
                const int id = active[slot];
                auto& change = changes[id];
                while (change.offset <= offset) {
                    set(id, change.value);
                    change.advance();
                }
                if (change.offset >= data.numSamples) {
                    active[slot] = active[--activeCount];
                } else {
                    ++slot;
                }
            }
            while (event.sampleOffset <= offset) {
                if (event.busIndex == 0) {
                    if (event.type == Event::kNoteOnEvent)
                        instrument.midi(event.noteOn.channel, event.noteOn.pitch, event.noteOn.velocity, true);
                    if (event.type == Event::kNoteOffEvent)
                        instrument.midi(event.noteOff.channel, event.noteOff.pitch, 0, false);
                }
                nextEvent();
            }
            outgoing.offset = offset;
            outgoing.ppq = ppq + offset * beatsPerSample;
            const auto sample = instrument.render(tempo, notes);
            if (sample.left != 0) silent &= ~uint64 {1};
            if (sample.right != 0) silent &= ~uint64 {2};
            if (outputs && bus->numChannels > 0 && outputs[0]) outputs[0][offset] = sample.left;
            if (outputs && bus->numChannels > 1 && outputs[1]) outputs[1][offset] = sample.right;
        }
        if (bus) bus->silenceFlags = silent;
        return kResultOk;
    }

    std::atomic<uint32> refs {1};
    std::atomic<int> preview {-1};
    std::atomic<bool> needsReset {true};
    std::array<std::atomic<double>, ParamCount> parameters {}, pending {};
    std::atomic<uint32> revision {0}, applied {0};
    Instrument instrument;
    bool eventInput = true, eventOutput = true;
    double sampleRate = 48000, tempo = 120;
};

constexpr const char* vendor = "Massa Audio";
constexpr const char* product = "MASSA";
constexpr const char* version = "1.1.0";

class Factory final : public IPluginFactory3 {
public:
    tresult PLUGIN_API queryInterface(const TUID id, void** result) override {
        if (!result) return kInvalidArgument;
        if (matches(id, FUnknown_iid) || matches(id, IPluginFactory_iid) || matches(id, IPluginFactory2_iid)
                || matches(id, IPluginFactory3_iid)) return expose(this, static_cast<IPluginFactory3*>(this), result);
        *result = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override {
        if (!info) return kInvalidArgument;
        *info = {vendor, "", "", PFactoryInfo::kUnicode};
        return kResultOk;
    }
    int32 PLUGIN_API countClasses() override { return 2; }
    tresult PLUGIN_API getClassInfo(int32 index, PClassInfo* info) override {
        if (!info || index < 0 || index >= countClasses()) return kInvalidArgument;
        *info = {index == 0 ? componentId : controllerId, PClassInfo::kManyInstances,
            index == 0 ? kVstAudioEffectClass : kVstComponentControllerClass, product};
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfo2(int32 index, PClassInfo2* info) override {
        if (!info || index < 0 || index >= countClasses()) return kInvalidArgument;
        *info = {index == 0 ? componentId : controllerId, PClassInfo::kManyInstances,
            index == 0 ? kVstAudioEffectClass : kVstComponentControllerClass, product,
            index == 0 ? kDistributable : 0, index == 0 ? "Instrument|Synth" : "",
            vendor, version, kVstVersionString};
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfoUnicode(int32 index, PClassInfoW* info) override {
        if (!info) return kInvalidArgument;
        PClassInfo2 narrow;
        if (getClassInfo2(index, &narrow) != kResultOk) return kInvalidArgument;
        *info = {};
        std::memcpy(info->cid, narrow.cid, sizeof(TUID));
        info->cardinality = narrow.cardinality;
        info->classFlags = narrow.classFlags;
        copyText(info->category, narrow.category);
        copyText(info->subCategories, narrow.subCategories);
        copyText(info->name, narrow.name);
        copyText(info->vendor, narrow.vendor);
        copyText(info->version, narrow.version);
        copyText(info->sdkVersion, narrow.sdkVersion);
        return kResultOk;
    }
    tresult PLUGIN_API setHostContext(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API createInstance(FIDString classId, FIDString interfaceId, void** result) override {
        if (!classId || !interfaceId || !result) return kInvalidArgument;
        *result = nullptr;
        IPluginBase* instance = nullptr;
        if (matches(classId, componentId)) instance = new (std::nothrow) Component;
        else if (matches(classId, controllerId)) instance = new (std::nothrow) Controller;
        else return kNoInterface;
        if (!instance) return kOutOfMemory;
        const auto outcome = instance->queryInterface(interfaceId, result);
        instance->release();
        return outcome;
    }
};

Factory factory;

} // namespace

Controller::~Controller() { terminate(); }

tresult Controller::queryInterface(const TUID id, void** result) {
    if (!result) return kInvalidArgument;
    if (matches(id, FUnknown_iid) || matches(id, IPluginBase_iid) || matches(id, IEditController_iid))
        return expose(this, static_cast<IEditController*>(this), result);
    if (matches(id, IConnectionPoint_iid)) return expose(this, static_cast<IConnectionPoint*>(this), result);
    *result = nullptr;
    return kNoInterface;
}

uint32 Controller::release() {
    const auto count = --refs;
    if (count == 0) delete this;
    return count;
}

tresult Controller::initialize(FUnknown* context) {
    const auto initial = defaults();
    for (int id = 0; id < ParamCount; ++id) values[id].store(initial[id], std::memory_order_relaxed);
    if (context && !host) context->queryInterface(IHostApplication_iid, reinterpret_cast<void**>(&host));
    return kResultOk;
}

tresult Controller::terminate() {
    replaceRef(connection, static_cast<IConnectionPoint*>(nullptr));
    replaceRef(handler, static_cast<IComponentHandler*>(nullptr));
    replaceRef(host, static_cast<IHostApplication*>(nullptr));
    return kResultOk;
}

tresult Controller::setComponentState(IBStream* stream) {
    Values state {};
    if (!readState(stream, state)) return kResultFalse;
    for (int i = 0; i < ParamCount; ++i) values[i].store(state[i], std::memory_order_relaxed);
    return kResultOk;
}

tresult Controller::getParameterInfo(int32 index, ParameterInfo& info) {
    if (index < 0 || index >= ParamCount) return kInvalidArgument;
    static const auto initial = defaults();
    info = {};
    info.id = specs[index].vstId;
    copyText(info.title, specs[index].name);
    copyText(info.shortTitle, specs[index].name);
    if (divisions(index) == 0) copyText(info.units, L"%");
    info.defaultNormalizedValue = initial[index];
    info.stepCount = divisions(index);
    info.flags = ParameterInfo::kCanAutomate;
    if (divisions(index) > 1 && index != Key) info.flags |= ParameterInfo::kIsList;
    if (index == Bypass) info.flags |= ParameterInfo::kIsBypass;
    return kResultOk;
}

tresult Controller::getParamStringByValue(ParamID id, ParamValue value, String128 string) {
    const int parameter = parameterIndex(id);
    if (parameter < 0 || !string) return kInvalidArgument;
    const auto label = valueText(parameter, clean(parameter, value));
    std::size_t i = 0;
    for (; i < label.size() && i < 127; ++i) string[i] = static_cast<TChar>(label[i]);
    string[i] = 0;
    return kResultOk;
}

tresult Controller::getParamValueByString(ParamID id, TChar* string, ParamValue& value) {
    const int parameter = parameterIndex(id);
    if (parameter < 0 || !string) return kInvalidArgument;
    std::wstring input;
    for (std::size_t i = 0; i < 128 && string[i]; ++i) input.push_back(static_cast<wchar_t>(string[i]));
    const int steps = divisions(parameter);
    for (int i = 0; steps > 0 && i <= steps; ++i) {
        const double candidate = i / static_cast<double>(steps);
        if (_wcsicmp(input.c_str(), valueText(parameter, candidate).c_str()) == 0) {
            value = candidate;
            return kResultOk;
        }
    }
    wchar_t* end = nullptr;
    const double number = std::wcstod(input.c_str(), &end);
    if (end == input.c_str() || !std::isfinite(number)) return kResultFalse;
    if (steps > 0) {
        const double index = number - specs[parameter].first;
        if (*end != 0 || index < 0 || index > steps || index != std::round(index)) return kResultFalse;
        value = normalized(parameter, static_cast<int>(index));
    } else {
        if (*end != 0 && std::wcscmp(end, L"%") != 0) return kResultFalse;
        value = clean(parameter, number / 100);
    }
    return kResultOk;
}

ParamValue Controller::normalizedParamToPlain(ParamID id, ParamValue value) {
    const int parameter = parameterIndex(id);
    if (parameter < 0) return 0;
    value = clean(parameter, value);
    return divisions(parameter) == 0 ? value * 100 : plain(parameter, value) + specs[parameter].first;
}

ParamValue Controller::plainParamToNormalized(ParamID id, ParamValue value) {
    const int parameter = parameterIndex(id);
    if (parameter < 0) return 0;
    const int steps = divisions(parameter);
    return clean(parameter, steps == 0 ? value / 100 : (value - specs[parameter].first) / steps);
}

ParamValue Controller::getParamNormalized(ParamID id) {
    const int parameter = parameterIndex(id);
    return parameter >= 0 ? value(parameter) : 0;
}

tresult Controller::setParamNormalized(ParamID id, ParamValue value) {
    const int parameter = parameterIndex(id);
    if (parameter < 0) return kInvalidArgument;
    values[parameter].store(clean(parameter, value), std::memory_order_relaxed);
    return kResultOk;
}

tresult Controller::setComponentHandler(IComponentHandler* next) {
    replaceRef(handler, next);
    return kResultOk;
}

IPlugView* Controller::createView(FIDString viewName) {
    return viewName && std::strcmp(viewName, ViewType::kEditor) == 0 ? createEditor(*this) : nullptr;
}

tresult Controller::connect(IConnectionPoint* other) {
    replaceRef(connection, other);
    return other ? kResultOk : kInvalidArgument;
}

tresult Controller::disconnect(IConnectionPoint* other) {
    if (other != connection) return kResultFalse;
    replaceRef(connection, static_cast<IConnectionPoint*>(nullptr));
    return kResultOk;
}

void Controller::begin(int id) { if (handler) handler->beginEdit(specs[id].vstId); }
void Controller::end(int id) { if (handler) handler->endEdit(specs[id].vstId); }

void Controller::change(int id, double value) {
    value = clean(id, value);
    if (value == this->value(id)) return;
    values[id].store(value, std::memory_order_relaxed);
    if (handler) handler->performEdit(specs[id].vstId, value);
}

bool Controller::audition(int midiNote) {
    if (!host || !connection) return false;
    IMessage* message = nullptr;
    TUID id;
    std::memcpy(id, IMessage_iid, sizeof(TUID));
    if (host->createInstance(id, id, reinterpret_cast<void**>(&message)) != kResultOk || !message) return false;
    message->setMessageID("massa.preview");
    auto* attributes = message->getAttributes();
    const bool sent = attributes && attributes->setInt("note", midiNote) == kResultOk
        && connection->notify(message) == kResultOk;
    message->release();
    return sent;
}

} // namespace massa

extern "C" __declspec(dllexport) Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory() {
    return &massa::factory;
}

extern "C" __declspec(dllexport) bool InitDll() { return true; }
extern "C" __declspec(dllexport) bool ExitDll() { return true; }
