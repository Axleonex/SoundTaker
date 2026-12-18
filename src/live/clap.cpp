#include "engine.hpp"
#include <clap/clap.h>
#include <cstring>
#include <new>

namespace {
constexpr const char* features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_ANALYZER,
                                    CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t descriptor{
    CLAP_VERSION, "com.github.axleonex.soundtaker.live", "SoundTaker Live", "SoundTaker",
    "https://github.com/Axleonex/SoundTaker", "", "", "0.1.0",
    "Passes audio through and extracts notes from a single melody.", features
};

struct Instance {
    clap_plugin_t plugin{};
    soundtaker::live::Engine engine;
    const clap_host_t* host{};
    bool native_notes{};
};

Instance& self(const clap_plugin_t* p) { return *static_cast<Instance*>(p->plugin_data); }

bool CLAP_ABI init(const clap_plugin_t* p) {
    auto& s = self(p);
    const auto* ports = static_cast<const clap_host_note_ports_t*>(
        s.host->get_extension(s.host, CLAP_EXT_NOTE_PORTS));
    s.native_notes = ports && (ports->supported_dialects(s.host) & CLAP_NOTE_DIALECT_CLAP);
    return true;
}

const clap_plugin_audio_ports_t audio{
    [](const clap_plugin_t*, bool) -> uint32_t { return 1; },
    [](const clap_plugin_t*, uint32_t index, bool input, clap_audio_port_info_t* info) {
        if (index || !info) return false;
        *info = {0, "Audio", CLAP_AUDIO_PORT_IS_MAIN, 2, CLAP_PORT_STEREO, 0};
        if (!input) std::strcpy(info->name, "Through");
        return true;
    }
};

const clap_plugin_note_ports_t notes{
    [](const clap_plugin_t*, bool input) -> uint32_t { return input ? 0 : 1; },
    [](const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info) {
        if (index || input || !info) return false;
        *info = {0, CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_CLAP, CLAP_NOTE_DIALECT_CLAP, "Notes"};
        return true;
    }
};

clap_process_status CLAP_ABI process(const clap_plugin_t* p, const clap_process_t* block) {
    if (!block->frames_count) return CLAP_PROCESS_CONTINUE;
    if (block->audio_inputs_count != 1 || block->audio_outputs_count != 1) return CLAP_PROCESS_ERROR;
    const auto& in = block->audio_inputs[0];
    auto& out = block->audio_outputs[0];
    if (!in.data32 || !out.data32 || in.channel_count != 2 || out.channel_count != 2)
        return CLAP_PROCESS_ERROR;
    out.constant_mask = in.constant_mask;
    auto& s = self(p);
    s.engine.process(in.data32[0], in.data32[1], out.data32[0], out.data32[1], block->frames_count,
        [&](unsigned at, int key, bool on) {
            const auto* events = block->out_events;
            if (!events) return false;
            if (s.native_notes) {
                clap_event_note_t event{};
                event.header = {sizeof(event), at, CLAP_CORE_EVENT_SPACE_ID,
                                uint16_t(on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
                event.note_id = -1;
                event.key = int16_t(key);
                event.velocity = on ? 100.0/127.0 : 0;
                return events->try_push(events, &event.header);
            }
            clap_event_midi_t event{};
            event.header = {sizeof(event), at, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
            event.data[0] = on ? 0x90 : 0x80;
            event.data[1] = uint8_t(key);
            event.data[2] = on ? 100 : 0;
            return events->try_push(events, &event.header);
        });
    return CLAP_PROCESS_CONTINUE;
}

const clap_plugin_t* CLAP_ABI create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    if (!host || !host->get_extension || !clap_version_is_compatible(host->clap_version) ||
        !id || std::strcmp(id, descriptor.id)) return nullptr;
    auto* s = new (std::nothrow) Instance;
    if (!s) return nullptr;
    s->host = host;
    s->plugin = {
        &descriptor, s, init,
        [](const clap_plugin_t* p) { delete &self(p); },
        [](const clap_plugin_t* p, double rate, uint32_t, uint32_t) { return self(p).engine.configure(rate); },
        [](const clap_plugin_t*) {},
        [](const clap_plugin_t*) { return true; },
        [](const clap_plugin_t* p) { self(p).engine.reset(); },
        [](const clap_plugin_t* p) { self(p).engine.reset(); },
        process,
        [](const clap_plugin_t*, const char* name) -> const void* {
            if (!std::strcmp(name, CLAP_EXT_AUDIO_PORTS)) return &audio;
            if (!std::strcmp(name, CLAP_EXT_NOTE_PORTS)) return &notes;
            return nullptr;
        },
        [](const clap_plugin_t*) {}
    };
    return &s->plugin;
}

const clap_plugin_factory_t factory{
    [](const clap_plugin_factory_t*) -> uint32_t { return 1; },
    [](const clap_plugin_factory_t*, uint32_t i) { return i ? nullptr : &descriptor; },
    create
};
}  // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{
    CLAP_VERSION, [](const char*) { return true; }, []() {},
    [](const char* id) -> const void* { return !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr; }
};
