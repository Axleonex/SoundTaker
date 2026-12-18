#include "engine.hpp"
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <atomic>
#include <cstring>
#include <new>

namespace {
using namespace Steinberg;
using namespace Steinberg::Vst;

constexpr TUID class_id = INLINE_UID(0x6B0DB9A3, 0xAA094061, 0x94AFD947, 0xF10642E0);
constexpr auto name = "SoundTaker Live";
constexpr auto vendor = "SoundTaker";

bool same(const TUID a, const TUID b) { return std::memcmp(a, b, sizeof(TUID)) == 0; }

// A single-component effect with no parameters or custom editor.
class Effect final : public IComponent, public IAudioProcessor, public IEditController {
    std::atomic<uint32> refs_{1};
    soundtaker::live::Engine engine_;
    int32 channels_ = 2;
    bool audio_in_{}, audio_out_{}, notes_{};

public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** out) override {
        if (!out) return kInvalidArgument;
        *out = nullptr;
        if (same(iid, FUnknown_iid) || same(iid, IPluginBase_iid) || same(iid, IComponent_iid))
            *out = static_cast<IComponent*>(this);
        else if (same(iid, IAudioProcessor_iid)) *out = static_cast<IAudioProcessor*>(this);
        else if (same(iid, IEditController_iid)) *out = static_cast<IEditController*>(this);
        else return kNoInterface;
        addRef();
        return kResultOk;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override {
        const auto n = --refs_;
        if (!n) delete this;
        return n;
    }
    tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API terminate() override { return kResultOk; }
    tresult PLUGIN_API getControllerClassId(TUID) override { return kNotImplemented; }
    tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount(MediaType type, BusDirection dir) override {
        if (dir != kInput && dir != kOutput) return 0;
        return type == kAudio || (type == kEvent && dir == kOutput) ? 1 : 0;
    }
    tresult PLUGIN_API getBusInfo(MediaType type, BusDirection dir, int32 i, BusInfo& bus) override {
        if (i || !getBusCount(type, dir)) return kInvalidArgument;
        bus = {};
        bus.mediaType = type;
        bus.direction = dir;
        bus.channelCount = type == kAudio ? channels_ : 1;
        const auto* label = type == kEvent ? u"Notes" : (dir == kInput ? u"Audio" : u"Through");
        std::copy_n(label, std::char_traits<char16_t>::length(label), bus.name);
        bus.busType = kMain;
        bus.flags = BusInfo::kDefaultActive;
        return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus(MediaType type, BusDirection dir, int32 i, TBool active) override {
        if (i || !getBusCount(type, dir)) return kInvalidArgument;
        if (type == kEvent) notes_ = active;
        else if (dir == kInput) audio_in_ = active;
        else audio_out_ = active;
        return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool) override { engine_.reset(); return kResultOk; }
    tresult PLUGIN_API setState(IBStream*) override { return kResultOk; }
    tresult PLUGIN_API getState(IBStream*) override { return kResultOk; }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 ni,
                                         SpeakerArrangement* out, int32 no) override {
        if (ni != 1 || no != 1 || !in || !out || *in != *out ||
            (*in != SpeakerArr::kMono && *in != SpeakerArr::kStereo)) return kResultFalse;
        channels_ = *in == SpeakerArr::kMono ? 1 : 2;
        return kResultOk;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection dir, int32 i, SpeakerArrangement& arr) override {
        if (i || !getBusCount(kAudio, dir)) return kInvalidArgument;
        arr = channels_ == 1 ? SpeakerArr::kMono : SpeakerArr::kStereo;
        return kResultOk;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override {
        return size == kSample32 ? kResultTrue : kResultFalse;
    }
    uint32 PLUGIN_API getLatencySamples() override { return 0; } // Dry audio is never delayed.
    uint32 PLUGIN_API getTailSamples() override { return 0; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        return setup.symbolicSampleSize == kSample32 && engine_.configure(setup.sampleRate)
            ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API setProcessing(TBool state) override {
        if (!state) engine_.reset();
        return kResultOk;
    }
    tresult PLUGIN_API process(ProcessData& block) override {
        if (!block.numSamples) return kResultOk;
        if (block.numSamples < 0 || block.symbolicSampleSize != kSample32) return kInvalidArgument;
        auto* in = audio_in_ && block.numInputs > 0 ? block.inputs : nullptr;
        auto* out = audio_out_ && block.numOutputs > 0 ? block.outputs : nullptr;
        const auto channel = [](AudioBusBuffers* bus, int i) -> float* {
            return bus && bus->numChannels > i && bus->channelBuffers32 ? bus->channelBuffers32[i] : nullptr;
        };
        const auto silent = in ? in->silenceFlags : uint64(3);
        if (out) out->silenceFlags = silent & ((1U << channels_) - 1);
        engine_.process(silent & 1 ? nullptr : channel(in, 0), silent & 2 ? nullptr : channel(in, 1),
                        channel(out, 0), channel(out, 1), block.numSamples,
            [&](unsigned at, int key, bool on) {
                if (!notes_ || !block.outputEvents) return false;
                Event event{};
                event.sampleOffset = int32(at);
                event.type = on ? Event::kNoteOnEvent : Event::kNoteOffEvent;
                if (on) event.noteOn = {0, int16(key), 0, 100.f/127.f, 0, -1};
                else event.noteOff = {0, int16(key), 0, -1, 0};
                return block.outputEvents->addEvent(event) == kResultOk;
            });
        return kResultOk;
    }

    tresult PLUGIN_API setComponentState(IBStream*) override { return kResultOk; }
    int32 PLUGIN_API getParameterCount() override { return 0; }
    tresult PLUGIN_API getParameterInfo(int32, ParameterInfo&) override { return kInvalidArgument; }
    tresult PLUGIN_API getParamStringByValue(ParamID, ParamValue, String128) override { return kInvalidArgument; }
    tresult PLUGIN_API getParamValueByString(ParamID, Vst::TChar*, ParamValue&) override { return kInvalidArgument; }
    ParamValue PLUGIN_API normalizedParamToPlain(ParamID, ParamValue v) override { return v; }
    ParamValue PLUGIN_API plainParamToNormalized(ParamID, ParamValue v) override { return v; }
    ParamValue PLUGIN_API getParamNormalized(ParamID) override { return 0; }
    tresult PLUGIN_API setParamNormalized(ParamID, ParamValue) override { return kInvalidArgument; }
    tresult PLUGIN_API setComponentHandler(IComponentHandler*) override { return kResultOk; }
    IPlugView* PLUGIN_API createView(FIDString) override { return nullptr; }
};

class Factory final : public IPluginFactory2 {
    std::atomic<uint32> refs_{1};
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void** out) override {
        if (!out) return kInvalidArgument;
        *out = nullptr;
        if (!same(iid, FUnknown_iid) && !same(iid, IPluginFactory_iid) && !same(iid, IPluginFactory2_iid))
            return kNoInterface;
        *out = static_cast<IPluginFactory2*>(this);
        addRef();
        return kResultOk;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override {
        const auto n = --refs_;
        if (!n) delete this;
        return n;
    }
    tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override {
        if (!info) return kInvalidArgument;
        *info = PFactoryInfo(vendor, "https://github.com/Axleonex/SoundTaker", "", 0);
        return kResultOk;
    }
    int32 PLUGIN_API countClasses() override { return 1; }
    tresult PLUGIN_API getClassInfo(int32 i, PClassInfo* info) override {
        if (i || !info) return kInvalidArgument;
        *info = PClassInfo(class_id, PClassInfo::kManyInstances, kVstAudioEffectClass, name);
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfo2(int32 i, PClassInfo2* info) override {
        if (i || !info) return kInvalidArgument;
        *info = PClassInfo2(class_id, PClassInfo::kManyInstances, kVstAudioEffectClass, name,
                            0, PlugType::kFxAnalyzer, vendor, "0.1.0", kVstVersionString);
        return kResultOk;
    }
    tresult PLUGIN_API createInstance(FIDString cid, FIDString iid, void** out) override {
        if (!out) return kInvalidArgument;
        *out = nullptr;
        if (!cid || !iid || !same(cid, class_id)) return kNoInterface;
        auto* p = new (std::nothrow) Effect;
        if (!p) return kOutOfMemory;
        const auto result = p->queryInterface(iid, out);
        p->release();
        return result;
    }
};
}  // namespace

extern "C" {
SMTG_EXPORT_SYMBOL Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory() {
    return new (std::nothrow) Factory;
}
#if defined(_WIN32)
SMTG_EXPORT_SYMBOL bool InitDll() { return true; }
SMTG_EXPORT_SYMBOL bool ExitDll() { return true; }
#else
SMTG_EXPORT_SYMBOL bool ModuleEntry(void*) { return true; }
SMTG_EXPORT_SYMBOL bool ModuleExit() { return true; }
#endif
}
