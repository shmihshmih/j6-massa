#pragma once

#include "Parameters.hpp"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include <atomic>
#include <cstring>

namespace massa {

namespace vst = Steinberg::Vst;
using namespace Steinberg;

inline constexpr TUID componentId = INLINE_UID(0x1AC0D42E, 0x4D4F4EE1, 0xAAFFD2D0, 0xEF566B2D);
inline constexpr TUID controllerId = INLINE_UID(0xFD16D716, 0x705D45BF, 0x8BFE20EC, 0xB3775880);

inline bool matches(const TUID a, const TUID b) { return std::memcmp(a, b, sizeof(TUID)) == 0; }

template<typename Object, typename Interface>
tresult expose(Object* object, Interface* entry, void** result) {
    *result = entry;
    object->addRef();
    return kResultOk;
}

template<typename Interface>
void replaceRef(Interface*& target, Interface* next) {
    if (next) next->addRef();
    if (target) target->release();
    target = next;
}

template<typename Char, std::size_t N, typename Input>
void copyText(Char (&output)[N], const Input* input) {
    std::size_t i = 0;
    while (i + 1 < N && input[i]) {
        output[i] = static_cast<Char>(input[i]);
        ++i;
    }
    output[i] = 0;
}

class Controller final : public vst::IEditController, public vst::IConnectionPoint {
public:
    ~Controller();
    tresult PLUGIN_API queryInterface(const TUID id, void** result) override;
    uint32 PLUGIN_API addRef() override { return ++refs; }
    uint32 PLUGIN_API release() override;
    tresult PLUGIN_API initialize(FUnknown* context) override;
    tresult PLUGIN_API terminate() override;
    tresult PLUGIN_API setComponentState(IBStream* stream) override;
    tresult PLUGIN_API setState(IBStream*) override { return kResultOk; }
    tresult PLUGIN_API getState(IBStream*) override { return kResultOk; }
    int32 PLUGIN_API getParameterCount() override { return ParamCount; }
    tresult PLUGIN_API getParameterInfo(int32 index, vst::ParameterInfo& info) override;
    tresult PLUGIN_API getParamStringByValue(vst::ParamID id, vst::ParamValue value, vst::String128 string) override;
    tresult PLUGIN_API getParamValueByString(vst::ParamID id, vst::TChar* string, vst::ParamValue& value) override;
    vst::ParamValue PLUGIN_API normalizedParamToPlain(vst::ParamID id, vst::ParamValue value) override;
    vst::ParamValue PLUGIN_API plainParamToNormalized(vst::ParamID id, vst::ParamValue plainValue) override;
    vst::ParamValue PLUGIN_API getParamNormalized(vst::ParamID id) override;
    tresult PLUGIN_API setParamNormalized(vst::ParamID id, vst::ParamValue value) override;
    tresult PLUGIN_API setComponentHandler(vst::IComponentHandler* next) override;
    IPlugView* PLUGIN_API createView(FIDString name) override;
    tresult PLUGIN_API connect(vst::IConnectionPoint* other) override;
    tresult PLUGIN_API disconnect(vst::IConnectionPoint* other) override;
    tresult PLUGIN_API notify(vst::IMessage*) override { return kResultFalse; }

    void begin(int id);
    void change(int id, double value);
    void end(int id);
    double value(int index) const { return values[index].load(std::memory_order_relaxed); }
    bool audition(int midiNote);

private:
    std::atomic<uint32> refs {1};
    std::array<std::atomic<double>, ParamCount> values {};
    vst::IHostApplication* host = nullptr;
    vst::IComponentHandler* handler = nullptr;
    vst::IConnectionPoint* connection = nullptr;
};

IPlugView* createEditor(Controller& controller);

} // namespace massa
