// Load real modules via their public ABIs. No DAW or audio device required.
#include <clap/clap.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {
void check(bool pass, const char* message) {
    if (!pass) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

class Library {
#ifdef _WIN32
    HMODULE lib;
#else
    void* lib;
#endif
public:
    explicit Library(const char* path) {
#ifdef _WIN32
        lib = LoadLibraryW(std::filesystem::absolute(path).c_str());
#else
        lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
        check(lib, path);
    }
    template<class T>
    T symbol(const char* name) {
#ifdef _WIN32
        const auto symbol = GetProcAddress(lib, name);
#else
        const auto symbol = dlsym(lib, name);
#endif
        check(symbol, name);
        return reinterpret_cast<T>(symbol);
    }
    ~Library() {
#ifdef _WIN32
        FreeLibrary(lib);
#else
        dlclose(lib);
#endif
    }
};

using namespace Steinberg;
using namespace Steinberg::Vst;
struct Note {
    unsigned frame;
    int key;
    bool operator==(const Note&) const = default;
};

struct Audio : IEventList {
    std::array<float, 1024> l{}, r{}, a{}, b{};
    float* in[2]{l.data(), r.data()};
    float* out[2]{a.data(), b.data()};
    unsigned base{}, count{};
    std::vector<Note> notes;
    bool refuse{};
    void record(unsigned at, int key, bool on) {
        check(at < count, "event outside block");
        check(notes.empty() || notes.back().frame <= base + at, "event order");
        notes.push_back({base + at, on ? key : -key});
    }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getEventCount() override { return 0; }
    tresult PLUGIN_API getEvent(int32, Event&) override { return kResultFalse; }
    tresult PLUGIN_API addEvent(Event& e) override {
        check(!e.busIndex, "unexpected event bus");
        if (refuse) return kResultFalse;
        if (e.type == Event::kNoteOnEvent) record(e.sampleOffset, e.noteOn.pitch, true);
        else if (e.type == Event::kNoteOffEvent) record(e.sampleOffset, e.noteOff.pitch, false);
        else check(false, "unexpected VST3 event");
        return kResultOk;
    }
};

template<class Run>
std::vector<Note> exercise(unsigned rate, Run run) {
    Audio audio;
    constexpr unsigned sizes[] = {1, 64, 127, 511, 1024};
    unsigned block = 0;
    while (audio.base < rate) {
        audio.count = std::min(sizes[block++ % 5], rate - audio.base);
        for (unsigned i = 0; i < audio.count; ++i) {
            const double t = double(audio.base + i) / rate;
            double hz = 0;
            if ((t >= 0.05 && t < 0.23) || (t >= 0.34 && t < 0.51)) hz = 220;
            if (t >= 0.63 && t < 0.82) hz = 440;
            // Repeat the last pitch without a gap. A new attack interrupts its decay.
            const double gain = t >= 0.63 && t < 0.73 ? 0.04 : 0.32;
            const auto value = float(gain * std::sin(6.283185307179586 * hz * t));
            audio.l[i] = t < 0.6 ? value : 0;
            audio.r[i] = -value;
            audio.a[i] = audio.b[i] = 99;
        }
        // Refuse the first note-off for several blocks to test release retry.
        audio.refuse = audio.base > rate * 0.23 && audio.base < rate * 0.29;
        run(audio);
        check(std::equal(audio.l.begin(), audio.l.begin()+audio.count, audio.a.begin()) &&
              std::equal(audio.r.begin(), audio.r.begin()+audio.count, audio.b.begin()), "audio changed");
        audio.base += audio.count;
    }
    constexpr int keys[] = {57, -57, 57, -57, 69, -69, 69, -69};
    constexpr double times[] = {0.05, 0.29, 0.34, 0.51, 0.63, 0.73, 0.73, 0.82};
    check(audio.notes.size() == std::size(keys), "expected four complete notes");
    for (unsigned i = 0; i < std::size(keys); ++i) {
        const auto [frame, key] = audio.notes[i];
        check(key == keys[i], "wrong pitch or stuck note");
        check(frame >= std::floor(times[i]*rate) && frame <= (times[i]+0.08)*rate, "note timing");
    }
    return audio.notes;
}

auto lv2(Library& lib, unsigned rate) {
    const auto get = lib.symbol<decltype(&lv2_descriptor)>("lv2_descriptor");
    const auto* desc = get(0);
    check(desc && !get(1) && !std::strcmp(desc->URI, "https://github.com/Axleonex/SoundTaker#live"), "LV2 scan");
    LV2_URID_Map map{nullptr, [](LV2_URID_Map_Handle, const char* uri) -> LV2_URID {
        if (!std::strcmp(uri, LV2_ATOM__Sequence)) return 1;
        return !std::strcmp(uri, LV2_MIDI__MidiEvent) ? 2 : 0;
    }};
    const LV2_Feature feature{LV2_URID__map, &map};
    const LV2_Feature* list[]{&feature, nullptr};
    check(!desc->instantiate(desc, rate, "", list+1), "missing required URID feature");
    auto h = desc->instantiate(desc, rate, "", list);
    check(h, "LV2 instantiate");
    desc->activate(h);
    auto result = exercise(rate, [&](Audio& x) {
        struct { LV2_Atom_Sequence seq; uint64_t storage[64]; } buf{};
        buf.seq.atom.size = x.refuse ? sizeof(buf.seq.body) : sizeof(buf)-sizeof(LV2_Atom);
        for (unsigned i = 0; i < 2; ++i) {
            desc->connect_port(h, i, x.in[i]);
            desc->connect_port(h, i+2, x.out[i]);
        }
        desc->connect_port(h, 4, &buf.seq);
        desc->run(h, x.count);
        check(buf.seq.atom.type == 1 && buf.seq.atom.size <= sizeof(buf)-sizeof(LV2_Atom), "LV2 bounds");
        LV2_ATOM_SEQUENCE_FOREACH(&buf.seq, ev) {
            check(ev->body.type == 2 && ev->body.size == 3, "LV2 event");
            auto* bytes = reinterpret_cast<const uint8_t*>(ev+1);
            x.record(unsigned(ev->time.frames), bytes[1], bytes[0] == 0x90);
        }
    });
    desc->cleanup(h);
    return result;
}

auto clap(Library& lib, const char* path, unsigned rate, bool native) {
    const auto* entry = lib.symbol<const clap_plugin_entry_t*>("clap_entry");
    check(entry->init(path), "CLAP init");
    const auto* f = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    check(f && f->get_plugin_count(f) == 1, "CLAP scan");
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    host.name = "SoundTaker test";
    host.version = "1";
    host.host_data = &native;
    host.get_extension = [](const clap_host_t* h, const char* id) -> const void* {
        static const clap_host_note_ports_t ports{
            [](const clap_host_t*) -> uint32_t { return CLAP_NOTE_DIALECT_CLAP; }, nullptr};
        return *static_cast<bool*>(h->host_data) && !std::strcmp(id, CLAP_EXT_NOTE_PORTS) ? &ports : nullptr;
    };
    const auto* p = f->create_plugin(f, &host, f->get_plugin_descriptor(f, 0)->id);
    check(p && p->init(p) && p->activate(p, rate, 1, 1024) && p->start_processing(p), "CLAP start");
    auto result = exercise(rate, [&](Audio& x) {
        clap_output_events_t events{&x, [](const clap_output_events_t* list, const clap_event_header_t* h) {
            auto& a = *static_cast<Audio*>(list->ctx);
            if (a.refuse) return false;
            if (h->type == CLAP_EVENT_MIDI) {
                const auto* data = reinterpret_cast<const clap_event_midi_t*>(h)->data;
                a.record(h->time, data[1], data[0] == 0x90);
            } else {
                a.record(h->time, reinterpret_cast<const clap_event_note_t*>(h)->key, h->type == CLAP_EVENT_NOTE_ON);
            }
            return true;
        }};
        clap_audio_buffer_t in{x.in, nullptr, 2, 0, 0}, out{x.out, nullptr, 2, 0, 0};
        clap_process_t block{};
        block.frames_count = x.count;
        block.audio_inputs_count = block.audio_outputs_count = 1;
        block.audio_inputs = &in;
        block.audio_outputs = &out;
        block.out_events = &events;
        check(p->process(p, &block) != CLAP_PROCESS_ERROR, "CLAP process");
    });
    p->stop_processing(p);
    p->deactivate(p);
    p->destroy(p);
    entry->deinit();
    return result;
}

auto vst3(Library& lib, unsigned rate) {
    auto* f = lib.symbol<IPluginFactory* (PLUGIN_API*)()>("GetPluginFactory")();
    PClassInfo info{};
    check(f && f->countClasses() == 1 && f->getClassInfo(0, &info) == kResultOk, "VST3 factory");
    void* obj = nullptr;
    check(f->createInstance(info.cid, IComponent_iid, &obj) == kResultOk, "VST3 component");
    auto* c = static_cast<IComponent*>(obj);
    check(c->initialize(nullptr) == kResultOk && c->getBusCount(kEvent, kOutput) == 1, "VST3 init");
    check(c->queryInterface(IAudioProcessor_iid, &obj) == kResultOk, "VST3 processor");
    auto* p = static_cast<IAudioProcessor*>(obj);
    ProcessSetup setup{kRealtime, kSample32, 1024, double(rate)};
    check(p->setupProcessing(setup) == kResultOk, "VST3 setup");
    c->activateBus(kAudio, kInput, 0, true);
    c->activateBus(kAudio, kOutput, 0, true);
    c->activateBus(kEvent, kOutput, 0, true);
    c->setActive(true);
    p->setProcessing(true);
    auto result = exercise(rate, [&](Audio& x) {
        AudioBusBuffers in, out;
        in.numChannels = out.numChannels = 2;
        in.channelBuffers32 = x.in;
        out.channelBuffers32 = x.out;
        ProcessData block{};
        block.numSamples = int32(x.count);
        block.symbolicSampleSize = kSample32;
        block.numInputs = block.numOutputs = 1;
        block.inputs = &in;
        block.outputs = &out;
        block.outputEvents = &x;
        check(p->process(block) == kResultOk, "VST3 process");
    });
    p->setProcessing(false);
    c->setActive(false);
    p->release();
    c->terminate();
    c->release();
    f->release();
    return result;
}
}  // namespace

int main(int argc, char** argv) {
    check(argc == 4, "provide paths to LV2, CLAP and VST3 modules");
    Library l(argv[1]), c(argv[2]), v(argv[3]);
#ifdef _WIN32
    check(v.symbol<bool(*)()>("InitDll")(), "InitDll");
#else
    check(v.symbol<bool(*)(void*)>("ModuleEntry")(nullptr), "ModuleEntry");
#endif
    for (auto rate : {44100U, 48000U, 96000U}) {
        auto reference = lv2(l, rate);
        check(clap(c, argv[2], rate, false) == reference, "CLAP MIDI parity");
        check(clap(c, argv[2], rate, true) == reference, "CLAP native note parity");
        check(vst3(v, rate) == reference, "VST3 event parity");
        std::printf("%u Hz: matching notes, timing, release retry and passthrough\n", rate);
    }
#ifdef _WIN32
    check(v.symbol<bool(*)()>("ExitDll")(), "ExitDll");
#else
    check(v.symbol<bool(*)()>("ModuleExit")(), "ModuleExit");
#endif
}
