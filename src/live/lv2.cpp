#include "engine.hpp"
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>
#include <cstring>
#include <new>

namespace {
struct Instance {
    soundtaker::live::Engine engine;
    LV2_URID sequence{}, midi{};
    float* audio[4]{};
    LV2_Atom_Sequence* events{};
};

LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const* features) {
    if (!features) return nullptr;
    for (; *features; ++features) {
        if (std::strcmp((*features)->URI, LV2_URID__map)) continue;
        const auto* map = static_cast<const LV2_URID_Map*>((*features)->data);
        if (!map || !map->map) return nullptr;
        auto* p = new (std::nothrow) Instance;
        if (!p) return nullptr;
        p->sequence = map->map(map->handle, LV2_ATOM__Sequence);
        p->midi = map->map(map->handle, LV2_MIDI__MidiEvent);
        if (p->sequence && p->midi && p->engine.configure(rate)) return p;
        delete p;
        return nullptr;
    }
    return nullptr;
}

void connect(LV2_Handle h, uint32_t port, void* data) {
    auto& p = *static_cast<Instance*>(h);
    if (port < 4) p.audio[port] = static_cast<float*>(data);
    if (port == 4) p.events = static_cast<LV2_Atom_Sequence*>(data);
}

void run(LV2_Handle h, uint32_t count) {
    auto& p = *static_cast<Instance*>(h);
    auto* seq = p.events;
    const auto capacity = seq ? seq->atom.size : 0U;
    if (capacity >= sizeof(LV2_Atom_Sequence_Body)) {
        seq->atom.type = p.sequence;
        seq->body = {};
        lv2_atom_sequence_clear(seq);
    } else {
        if (seq) seq->atom.size = 0;
        seq = nullptr;
    }
    p.engine.process(p.audio[0], p.audio[1], p.audio[2], p.audio[3], count,
        [&](unsigned at, int key, bool on) {
            struct Message { LV2_Atom_Event event; uint8_t bytes[8]; };
            if (!seq || capacity - seq->atom.size < sizeof(Message)) return false;
            Message msg{};
            msg.event.time.frames = at;
            msg.event.body = {3, p.midi};
            msg.bytes[0] = on ? 0x90 : 0x80;
            msg.bytes[1] = static_cast<uint8_t>(key);
            msg.bytes[2] = on ? 100 : 0;
            return lv2_atom_sequence_append_event(seq, capacity, &msg.event) != nullptr;
        });
}

const LV2_Descriptor descriptor{
    "https://github.com/Axleonex/SoundTaker#live", instantiate, connect,
    [](LV2_Handle h) { static_cast<Instance*>(h)->engine.reset(); }, run,
    nullptr, [](LV2_Handle h) { delete static_cast<Instance*>(h); }, nullptr
};
}  // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index) {
    return index == 0 ? &descriptor : nullptr;
}
