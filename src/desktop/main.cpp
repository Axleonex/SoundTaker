#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <initguid.h>
#include <mmsystem.h>
#include <objbase.h>
#include <oleacc.h>
#include <psapi.h>
#include <shellapi.h>
#include <uiautomation.h>
#include "soundtaker/exports.hpp"
#include "media.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <limits>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifndef EVENT_OBJECT_LIVEREGIONCHANGED
#define EVENT_OBJECT_LIVEREGIONCHANGED 0x8019
#endif

namespace {
namespace fs = std::filesystem;
using namespace soundtaker;
using namespace soundtaker::desktop;
using Sample = std::uint64_t;
using Notes = std::vector<Note>;
constexpr std::size_t max_project_notes = 100000;
constexpr wchar_t klass[] = L"SoundTakerBeta";
constexpr int gutter = 78, wave_top = 192, roll_top = 300, row = 18;
constexpr COLORREF base = RGB(16,23,32), tile = RGB(27,40,56),
                   grid = RGB(48,65,83), ink = RGB(238,245,251),
                   sub = RGB(178,197,214), accent = RGB(107,224,195),
                   hot = RGB(255,191,120);
enum Control { open_wav=100, open_project, transcribe_wav, save_project, export_notes,
    play_wav, stop_wav, toggle_loop, audition_note, zoom_out, zoom_in, undo_edit,
    redo_edit, add_note, delete_note, apply_note, start_label, end_label, pitch_label,
    start_edit, end_edit, pitch_edit, time_scroll, status_text, previous_note, next_note,
    hear_source, show_exports, save_as, selection_text, try_demo, guide_text };
// Keep keyboard traversal in visual reading order. Numeric IDs stay stable.
const std::array buttons{
    std::pair{open_wav,L"Open audio"}, std::pair{open_project,L"Open project"},
    std::pair{try_demo,L"Try demo"}, std::pair{transcribe_wav,L"Transcribe"},
    std::pair{save_project,L"Save project"}, std::pair{save_as,L"Save as"},
    std::pair{export_notes,L"Export"}, std::pair{show_exports,L"Open export folder"},
    std::pair{play_wav,L"Play"}, std::pair{stop_wav,L"Stop"},
    std::pair{toggle_loop,L"Loop off"}, std::pair{previous_note,L"Previous note"},
    std::pair{next_note,L"Next note"}, std::pair{hear_source,L"Hear source"},
    std::pair{audition_note,L"Audition"}, std::pair{zoom_out,L"Zoom out"},
    std::pair{zoom_in,L"Zoom in"}, std::pair{undo_edit,L"Undo"},
    std::pair{redo_edit,L"Redo"}, std::pair{add_note,L"Add"},
    std::pair{delete_note,L"Delete"}, std::pair{apply_note,L"Apply"}};
enum class Drag { none, seek, loop, move, resize };
enum class Operation { none, inspect_media, open, transcribe, export_notes };

class LiveLabels {
    static constexpr DWORD client_object=static_cast<DWORD>(OBJID_CLIENT);
    IAccPropServices* properties_{};
    bool initialized_{SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))};
public:
    LiveLabels() {
        if(initialized_)
            CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,
                             IID_IAccPropServices,reinterpret_cast<void**>(&properties_));
    }
    ~LiveLabels() {
        if(properties_) properties_->Release();
        if(initialized_) CoUninitialize();
    }
    void register_label(HWND label) const {
        if(!properties_) return;
        VARIANT property{};
        property.vt=VT_I4;
        property.lVal=Polite;
        properties_->SetHwndProp(label,client_object,CHILDID_SELF,LiveSetting_Property_GUID,property);
    }
    void clear(HWND label) const {
        if(properties_)
            properties_->ClearHwndProps(label,client_object,CHILDID_SELF,&LiveSetting_Property_GUID,1);
    }
    void update(HWND label,const std::wstring& text,std::wstring& previous) const {
        if(text==previous) return;
        SetWindowTextW(label,text.c_str());
        previous=text;
        if(properties_)
            NotifyWinEvent(EVENT_OBJECT_LIVEREGIONCHANGED,label,OBJID_CLIENT,CHILDID_SELF);
    }
};

class DesktopTrace {
    using Clock=std::chrono::steady_clock;
    struct Event {const char* stage; double milliseconds; double qpc_milliseconds; double value;};
    const Clock::time_point started_=Clock::now();
    LARGE_INTEGER qpc_rate_{};
    std::ofstream file_;
    std::vector<Event> events_;
    std::size_t dropped_{};
public:
    explicit DesktopTrace(const fs::path& path) {
        if(!path.empty()) {
            file_.open(path,std::ios::binary);
            if(file_) {
                QueryPerformanceFrequency(&qpc_rate_);
                events_.reserve(4096);
            }
        }
    }
    ~DesktopTrace() {
        if(!file_) return;
        PROCESS_MEMORY_COUNTERS memory{};
        memory.cb=sizeof(memory);
        if(K32GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory))) {
            mark("peak_working_set_bytes",static_cast<double>(memory.PeakWorkingSetSize));
        }
        file_.imbue(std::locale::classic());
        file_<<"stage,elapsed_ms,qpc_ms,value\n"<<std::fixed<<std::setprecision(4);
        for(const auto& item:events_)
            file_<<item.stage<<','<<item.milliseconds<<','<<item.qpc_milliseconds<<','<<item.value<<'\n';
        if(dropped_) file_<<"events_dropped,0,0,"<<dropped_<<'\n';
    }
    bool enabled() const {return file_.is_open();}
    void mark(const char* stage,double value=0) {
        if(!enabled()) return;
        if(events_.size()==100000) {++dropped_;return;}
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        events_.push_back({stage,std::chrono::duration<double,std::milli>(Clock::now()-started_).count(),
                           1000.0*double(counter.QuadPart)/double(qpc_rate_.QuadPart),value});
    }
};

std::wstring wide(std::string_view value) {
    if (value.empty()) return {};
    const auto length = static_cast<int>(value.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), length, nullptr, 0);
    if (!count) return std::wstring(value.begin(), value.end());
    std::wstring s(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), length, s.data(), count);
    return s;
}

std::wstring seconds(Sample at, unsigned rate, int digits = 3) {
    std::wostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(digits) << double(at)/rate;
    return out.str();
}

struct FileStamp {
    std::uintmax_t bytes{};
    fs::file_time_type modified{};
    bool operator==(const FileStamp&) const = default;
};

FileStamp wav_stamp(const fs::path& file) {
    return {fs::file_size(file), fs::last_write_time(file)};
}

struct Recording {
    fs::path path;
    fs::path imported_from;
    std::shared_ptr<ScratchDirectory> temporary;
    AudioInfo info;
    FileStamp stamp;
    std::uint64_t fingerprint = 14695981039346656037ULL;
    std::vector<short> pcm;
    std::vector<std::pair<short,short>> peaks;
};
constexpr std::size_t peak_span = 256;

Recording read_wav(const fs::path& path) {
    const auto initial_stamp = wav_stamp(path);
    WavReader audio(path);
    Recording rec;
    rec.path=fs::absolute(path).lexically_normal();
    rec.info=audio.info();
    rec.stamp=initial_stamp;
    if (!rec.info.samples || rec.info.samples > 1200ULL * rec.info.sample_rate)
        throw std::runtime_error("Open a nonempty recording up to 20 minutes long.");
    rec.pcm.reserve(static_cast<std::size_t>(rec.info.samples));
    std::array<float,4096> block{};
    for (std::size_t count; (count=audio.read(block));) {
        for (std::size_t i=0;i<count;++i) {
            rec.fingerprint=(rec.fingerprint ^ std::bit_cast<std::uint32_t>(block[i]))*1099511628211ULL;
            rec.pcm.push_back(static_cast<short>(std::lround(std::clamp(block[i],-1.0F,1.0F)*32767)));
        }
    }
    const auto data=std::span(rec.pcm);
    for (std::size_t at=0;at<data.size();at+=peak_span) {
        const auto span=data.subspan(at,std::min(peak_span,data.size()-at));
        const auto [lo,hi]=std::minmax_element(span.begin(),span.end());
        rec.peaks.emplace_back(*lo,*hi);
    }
    if(wav_stamp(path)!=initial_stamp) throw std::runtime_error("The WAV changed while it was loading.");
    return rec;
}

struct Project {
    Recording rec;
    Settings settings{.detector=Detector::mpm};
    Notes notes;
};

struct InspectedMedia {
    fs::path path;
    FileStamp stamp;
    std::vector<AudioTrack> tracks;
};

InspectedMedia inspect_recording(fs::path file) {
    file=fs::absolute(file).lexically_normal();
    const auto stamp=wav_stamp(file);
    auto tracks=inspect_media(file);
    if(wav_stamp(file)!=stamp) throw std::runtime_error("The media file changed while it was opening.");
    return {std::move(file),stamp,std::move(tracks)};
}

Recording import_recording(const InspectedMedia& media,const AudioTrack& track) {
    auto temporary=std::make_shared<ScratchDirectory>();
    if(wav_stamp(media.path)!=media.stamp)
        throw std::runtime_error("The media file changed. Reopen it before importing.");
    auto recording=read_wav(decode_media(media.path,track,*temporary));
    if(wav_stamp(media.path)!=media.stamp)
        throw std::runtime_error("The media file changed during audio import.");
    recording.imported_from=media.path.filename();
    recording.temporary=std::move(temporary);
    return recording;
}

// Synthesized locally. Use the regular linked-WAV path for editing, saving
// and export so the example exercises the same workflow as an imported file.
Project example_project() {
    auto scratch=std::make_shared<ScratchDirectory>();
    const auto path=scratch->path()/"Cedar melody.wav";
    constexpr int rate=48000;
    constexpr std::array pitches{52,55,59,64,62,59,57,55,52,55,59,62,64,67,64,59,57,55,52};
    constexpr std::array lengths{4,2,2,4,2,2,4,4,4,2,2,4,2,2,4,4,4,4,8};
    std::vector<short> samples;
    samples.reserve(8*rate);
    for(std::size_t n=0;n<pitches.size();++n) {
        const double freq=440*std::pow(2.0,(pitches[n]-69)/12.0);
        const int count=lengths[n]*rate/8;
        const double gain=.55+.12*std::cos(2.0*n);
        for(int i=0;i<count;++i) {
            const double t=double(i)/rate, a=6.283185307179586*freq*t;
            const double envelope=std::min({1.0,t*250,(count-i)/900.0})*std::exp(-4*t);
            const double pluck=std::sin(a)+.44*std::sin(2*a)*std::exp(-4*t)+.23*std::sin(3*a)*std::exp(-8*t);
            samples.push_back(static_cast<short>(std::clamp(std::floor(32768*gain*envelope*pluck+.5),-32768.,32767.)));
        }
    }
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    const auto bytes=static_cast<std::uint32_t>(samples.size()*sizeof(short));
    const auto word=[&](std::uint32_t value){out.write(reinterpret_cast<const char*>(&value),4);};
    out.write("RIFF",4);word(36+bytes);out.write("WAVEfmt ",8);
    word(16);word(0x00010001);word(rate);word(rate*2);word(0x00100002);
    out.write("data",4);word(bytes);
    out.write(reinterpret_cast<const char*>(samples.data()),bytes);
    out.close();
    Project doc;
    doc.rec=read_wav(path);
    doc.rec.imported_from=path.filename();
    doc.rec.temporary=std::move(scratch);
    return doc;
}

const fs::path& source_name(const Recording& rec) {
    return rec.imported_from.empty()?rec.path:rec.imported_from;
}

void copy_source(const fs::path& source,FileStamp stamp,const fs::path& destination) {
    if(wav_stamp(source)!=stamp)
        throw std::runtime_error("The source WAV changed. Reopen the recording and try again.");
    fs::copy_file(source,destination);
    if(wav_stamp(source)!=stamp)
        throw std::runtime_error("The source WAV changed while it was being copied.");
}

void save(const fs::path& path,Project& doc) {
    if(doc.notes.size()>max_project_notes)
        throw std::runtime_error("A project can store up to 100,000 notes.");
    if(!extension_is(path,L".stk"))
        throw std::runtime_error("Project files must use the .stk extension.");
    if(fs::exists(path)&&fs::equivalent(path,doc.rec.path))
        throw std::runtime_error("The project cannot replace its source WAV.");
    const auto directory=fs::absolute(path).lexically_normal().parent_path();
    const ScratchDirectory scratch(directory);
    const auto temp=scratch.path()/"project.stk";
    const bool imported=!doc.rec.imported_from.empty();
    const bool make_sidecar=imported && (doc.rec.temporary || doc.rec.path.parent_path()!=directory);
    auto audio_path=doc.rec.path;
    const auto scratch_audio=scratch.path()/"recording.wav";
    if(make_sidecar) {
        audio_path=directory/(scratch.path().filename().wstring()+L"-audio.wav");
        copy_source(doc.rec.path,doc.rec.stamp,scratch_audio);
    }
    const auto relative=audio_path.lexically_relative(directory);
    const auto utf8=(relative.empty()?audio_path:relative).u8string();
    bool sidecar_written=false;
    FileStamp saved_audio_stamp{};
    try {
        std::ofstream out(temp,std::ios::binary);
        out.exceptions(std::ios::badbit|std::ios::failbit);
        out.imbue(std::locale::classic());
        out<<"SoundTakerProject "<<(imported?2:1)<<'\n'
           <<std::quoted(std::string(reinterpret_cast<const char*>(utf8.data()),utf8.size()))<<'\n';
        if(imported) {
            const auto original=doc.rec.imported_from.u8string();
            out<<std::quoted(std::string(reinterpret_cast<const char*>(original.data()),original.size()))<<'\n';
        }
        out<<doc.rec.info.sample_rate<<' '<<doc.rec.info.samples<<' '<<doc.rec.fingerprint<<'\n'
           <<doc.notes.size()<<'\n'<<std::setprecision(17);
        for(const auto& n:doc.notes)
            out<<n.start_sample<<' '<<n.end_sample<<' '<<n.midi<<' '<<n.deviation_cents<<' '<<int(n.review)<<' '<<int(n.origin)<<'\n';
        out.close();
        if(make_sidecar) {
            if(!MoveFileExW(scratch_audio.c_str(),audio_path.c_str(),MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Could not save the decoded audio next to the project.");
            sidecar_written=true;
            saved_audio_stamp=wav_stamp(audio_path);
        }
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not save the project file.");
    } catch (...) {
        std::error_code ignored;
        if(sidecar_written) fs::remove(audio_path,ignored);
        throw;
    }
    if(make_sidecar) {
        doc.rec.path=std::move(audio_path);
        doc.rec.stamp=saved_audio_stamp;
        doc.rec.temporary.reset();
    }
}

class LinkedWavProblem : public std::runtime_error {
public:
    explicit LinkedWavProblem(fs::path file,const char* problem)
        : std::runtime_error(problem), path(std::move(file)) {}
    const fs::path path;
};

Project reopen(const fs::path& path,const std::optional<fs::path>& replacement={}) {
    std::ifstream in(path,std::ios::binary);
    in.imbue(std::locale::classic());
    std::string magic, audio, original;
    unsigned version{}, rate{};
    Sample duration{}, previous{};
    std::uint64_t fingerprint{};
    std::size_t count{};
    const auto invalid=[] {return std::runtime_error("Invalid or unsupported SoundTaker project.");};
    if(!(in>>magic>>version>>std::quoted(audio)) || magic!="SoundTakerProject" ||
       (version!=1 && version!=2) || audio.empty() || audio.size()>32768)
        throw invalid();
    if(version==2 && (!(in>>std::quoted(original)) || original.empty() || original.size()>32768))
        throw invalid();
    if(!(in>>rate>>duration>>fingerprint>>count) || count>max_project_notes)
        throw invalid();
    Project doc;
    doc.notes.reserve(count);
    for(std::size_t i=0;i<count;++i) {
        Note n{};
        int review{}, origin{};
        if(!(in>>n.start_sample>>n.end_sample>>n.midi>>n.deviation_cents>>review>>origin) ||
           n.start_sample<previous || n.start_sample>=n.end_sample || n.end_sample>duration ||
           n.midi<0 || n.midi>127 || !std::isfinite(n.deviation_cents) || (review!=0 && review!=1) || (origin!=0 && origin!=1)) throw invalid();
        n.review=static_cast<Review>(review);
        n.origin=static_cast<Origin>(origin);
        previous=n.end_sample;
        doc.notes.push_back(n);
    }
    if(in>>magic) throw invalid();
    auto input=fs::path(wide(audio));
    if(input.is_relative()) input=fs::absolute(path).parent_path()/input;
    if(replacement) input=*replacement;
    if(!fs::exists(input))
        throw LinkedWavProblem(input,"The project's linked WAV could not be found.");
    doc.rec=read_wav(input);
    if(doc.rec.info.sample_rate!=rate || doc.rec.info.samples!=duration || doc.rec.fingerprint!=fingerprint)
        throw LinkedWavProblem(input,"This WAV does not match the recording saved with the project.");
    if(version==2) doc.rec.imported_from=fs::path(wide(original)).filename();
    return doc;
}

void write_project_exports(const fs::path& path,const Project& doc) {
    write_exports(path,source_name(doc.rec),doc.rec.info,doc.settings,doc.notes);
}

std::wstring channel_label(const AudioInfo& info) {
    if(info.selection=="average") return L"Stereo mix";
    if(info.selection=="left") return L"Left";
    if(info.selection=="right") return L"Right";
    return L"Mono";
}

class Playback {
    HWAVEOUT device_{};
    std::array<WAVEHDR,2> data_{};
    std::size_t prepared_{};
    bool unavailable_once_{};

    void queue(std::span<const short> samples,bool looping) {
        if(samples.empty()) return;
        auto& buffer=data_[prepared_];
        buffer.lpData=reinterpret_cast<LPSTR>(const_cast<short*>(samples.data()));
        buffer.dwBufferLength=static_cast<DWORD>(samples.size_bytes());
        if(looping) {
            buffer.dwFlags=WHDR_BEGINLOOP|WHDR_ENDLOOP;
            buffer.dwLoops=10000;
        }
        if(waveOutPrepareHeader(device_,&buffer,sizeof(buffer))!=MMSYSERR_NOERROR)
            throw std::runtime_error("Could not prepare WAV playback.");
        ++prepared_;
        if(waveOutWrite(device_,&buffer,sizeof(buffer))!=MMSYSERR_NOERROR)
            throw std::runtime_error("Could not start WAV playback.");
    }
public:
    explicit Playback(bool unavailable_once):unavailable_once_(unavailable_once) {}
    ~Playback() { stop(); }
    void stop() {
        if(!device_) return;
        waveOutReset(device_);
        for(std::size_t i=0;i<prepared_;++i)
            waveOutUnprepareHeader(device_,&data_[i],sizeof(data_[i]));
        waveOutClose(device_);
        device_=nullptr;
        data_={};
        prepared_=0;
    }
    void start(std::span<const short> samples,unsigned rate,std::span<const short> loop={}) {
        stop();
        if((samples.empty()&&loop.empty()) || samples.size_bytes()>std::numeric_limits<DWORD>::max() ||
           loop.size_bytes()>std::numeric_limits<DWORD>::max())
            throw std::runtime_error("There is no playable audio in the selected range.");
        WAVEFORMATEX format{WAVE_FORMAT_PCM,1,rate,rate*2,2,16,0};
        // The diagnostic uses a real WinMM rejection without changing any Windows sound settings.
        const UINT device_id=std::exchange(unavailable_once_,false)?waveOutGetNumDevs():WAVE_MAPPER;
        if(waveOutOpen(&device_,device_id,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
            device_=nullptr;
            throw std::runtime_error("Windows could not open the audio output device. Check your Windows sound output, then try playback again.");
        }
        try {
            queue(samples,false);
            queue(loop,true);
        } catch(...) {
            stop();
            throw;
        }
    }
    bool active() const {return device_!=nullptr;}
    bool done() const {return prepared_&&(data_[prepared_-1].dwFlags&WHDR_DONE);}
    std::optional<Sample> position(unsigned rate) const {
        if(!active()) return {};
        MMTIME time{};
        time.wType=TIME_SAMPLES;
        if(waveOutGetPosition(device_,&time,sizeof(time))!=MMSYSERR_NOERROR) return {};
        if(time.wType==TIME_SAMPLES) return time.u.sample;
        if(time.wType==TIME_BYTES) return time.u.cb/2;
        if(time.wType==TIME_MS) return Sample(time.u.ms)*rate/1000;
        return {};
    }
};

std::optional<fs::path> dialog(HWND owner,bool writing,const wchar_t* title,
                              const wchar_t* filter,const wchar_t* extension,
                              std::wstring_view suggested={}) {
    std::array<wchar_t,32768> buffer{};
    std::copy_n(suggested.begin(),std::min(suggested.size(),buffer.size()-1),buffer.begin());
    OPENFILENAMEW file{};
    file.lStructSize=sizeof(file); file.hwndOwner=owner;
    file.lpstrFile=buffer.data(); file.nMaxFile=static_cast<DWORD>(buffer.size());
    file.lpstrFilter=filter; file.lpstrDefExt=extension; file.lpstrTitle=title;
    file.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_EXPLORER|(writing?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(!(writing?GetSaveFileNameW(&file):GetOpenFileNameW(&file))) {
        if(CommDlgExtendedError()) throw std::runtime_error("Could not open the Windows file picker.");
        return {};
    }
    return fs::path(buffer.data());
}

unsigned choose_menu(HWND owner,HWND button,std::span<const std::wstring> choices,
                     const wchar_t* heading=nullptr) {
    const auto menu=CreatePopupMenu();
    if(!menu) throw std::runtime_error("Windows could not open the selection menu.");
    const auto append=[&](UINT flags,UINT_PTR id,const wchar_t* label) {
        if(AppendMenuW(menu,flags,id,label)) return;
        DestroyMenu(menu);
        throw std::runtime_error("Windows could not add a selection to the menu.");
    };
    if(heading) {
        append(MF_STRING|MF_GRAYED,0,heading);
        append(MF_SEPARATOR,0,nullptr);
    }
    for(std::size_t index=0;index<choices.size();++index)
        append(MF_STRING,index+1,choices[index].c_str());
    SetMenuDefaultItem(menu,1,FALSE);
    RECT at{};
    GetWindowRect(button,&at);
    const auto selected=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                                       at.left,at.bottom,0,owner,nullptr);
    DestroyMenu(menu);
    return static_cast<unsigned>(selected);
}

enum class DesktopExport { midi, labels, csv, json, wav, all_notes, lmms };

struct ExportChoice {
    DesktopExport format;
    const wchar_t* name;
    const wchar_t* filter;
    const wchar_t* extension;
};

constexpr std::array export_choices{
    ExportChoice{DesktopExport::midi,L"MIDI (.mid)",L"MIDI (*.mid)\0*.mid\0\0",L"mid"},
    ExportChoice{DesktopExport::labels,L"Audacity labels (.txt)",L"Audacity labels (*.txt)\0*.txt\0\0",L"txt"},
    ExportChoice{DesktopExport::csv,L"Note table (.csv)",L"Note table (*.csv)\0*.csv\0\0",L"csv"},
    ExportChoice{DesktopExport::wav,L"Source audio (.wav)",L"PCM WAV (*.wav)\0*.wav\0\0",L"wav"},
    ExportChoice{DesktopExport::all_notes,L"All note formats (folder)",L"Export folder name\0*.*\0\0",nullptr},
    ExportChoice{DesktopExport::json,L"Note data (.json)",L"Note data (*.json)\0*.json\0\0",L"json"},
    ExportChoice{DesktopExport::lmms,L"LMMS project (.mmp)",L"LMMS project (*.mmp)\0*.mmp\0\0",L"mmp"}
};

void write_desktop_export(const fs::path& out,DesktopExport format,const fs::path& source,
                          FileStamp stamp,const fs::path& source_label,const AudioInfo& info,
                          const Settings& settings,std::span<const Note> notes,bool replace) {
    if(format==DesktopExport::all_notes) {
        write_exports(out,source_label,info,settings,notes);
        return;
    }
    if(fs::exists(out) && fs::equivalent(out,source))
        throw std::runtime_error("Choose a destination separate from the recording linked to this project.");
    const ScratchDirectory scratch(out.parent_path());
    const auto staged=scratch.path()/"export";
    if(format==DesktopExport::wav) {
        copy_source(source,stamp,staged);
    } else {
        NoteExport note_format{};
        switch(format) {
        case DesktopExport::lmms: note_format=NoteExport::lmms; break;
        case DesktopExport::midi: note_format=NoteExport::midi; break;
        case DesktopExport::labels: note_format=NoteExport::labels; break;
        case DesktopExport::csv: note_format=NoteExport::csv; break;
        case DesktopExport::json: note_format=NoteExport::json; break;
        default: throw std::invalid_argument("Unknown export format.");
        }
        write_note_export(staged,note_format,source_label,info,settings,notes);
    }
    const DWORD flags=MOVEFILE_WRITE_THROUGH | (replace?MOVEFILE_REPLACE_EXISTING:0);
    if(!MoveFileExW(staged.c_str(),out.c_str(),flags))
        throw std::runtime_error("Could not save the export to the selected location.");
}

void fill(HDC dc,RECT r,COLORREF rgb) {
    const auto brush=CreateSolidBrush(rgb);
    FillRect(dc,&r,brush);
    DeleteObject(brush);
}
void stroke(HDC dc,COLORREF rgb,int x,int y,int xx,int yy) {
    const auto old=SelectObject(dc,GetStockObject(DC_PEN));
    SetDCPenColor(dc,rgb);
    MoveToEx(dc,x,y,nullptr);
    LineTo(dc,xx,yy);
    SelectObject(dc,old);
}
void label(HDC dc,std::wstring_view s,RECT r,COLORREF color,UINT format=DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS) {
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(dc,s.data(),static_cast<int>(s.size()),&r,format);
}


class Editor {
    struct Revision {
        Notes notes;
        std::optional<std::size_t> selection;
        std::uint64_t id;
    };
    HWND window_{};
    mutable DesktopTrace trace_;
    LiveLabels live_;
    std::wstring status_label_=L"Open audio (Ctrl+O), open a project (Ctrl+Shift+O) or choose Try demo.";
    std::wstring selection_label_=L"No note selected";
    std::array<RECT,3> field_boxes_{};
    HFONT font_{}, heading_{}, display_{}, strong_{};
    mutable HDC background_{};
    mutable HBITMAP background_bitmap_{};
    mutable HGDIOBJ original_bitmap_{};
    mutable SIZE background_size_{};
    mutable bool background_dirty_=true;
    std::array<HWND,guide_text-open_wav+1> ui_{};
    std::optional<Project> doc_;
    std::future<Project> job_;
    std::future<InspectedMedia> probe_job_;
    fs::path opened_path_, next_path_, export_path_, pending_export_path_;
    bool pending_export_directory_{};
    Operation operation_{};
    bool loop_{}, audition_{}, relinking_{};
    bool cancel_capture_once_{};
    std::uint64_t revision_{}, saved_revision_{}, next_revision_{};
    std::vector<Revision> undo_, redo_;
    std::optional<std::size_t> selected_;
    Sample cursor_{}, origin_{}, visible_{}, audio_from_{}, audio_to_{}, anchor_{}, seek_preview_{};
    std::pair<Sample,Sample> loop_range_{}, prior_loop_range_{}, audio_loop_{};
    int bottom_pitch_=42, active_pitch_=52;
    Drag drag_{};
    Note preview_{};
    std::vector<short> tone_;
    Playback audio_;

    HWND control(int id) const {return ui_[id-open_wav];}
    bool busy() const {return operation_!=Operation::none;}
    bool dirty() const {return revision_!=saved_revision_;}
    void status(const std::wstring& text) {live_.update(control(status_text),text,status_label_);}
    void invalidate(bool content_changed=true) const {
        background_dirty_ |= content_changed;
        InvalidateRect(window_,nullptr,FALSE);
    }
    void release_background() const {
        if(background_) {
            if(original_bitmap_) SelectObject(background_,original_bitmap_);
            DeleteDC(background_);
        }
        if(background_bitmap_) DeleteObject(background_bitmap_);
        background_=nullptr;
        background_bitmap_=nullptr;
        original_bitmap_=nullptr;
        background_size_={};
    }
    void prepare_background(HDC screen,RECT area) const {
        const SIZE size{std::max(1L,area.right),std::max(1L,area.bottom)};
        if(background_&&size.cx==background_size_.cx&&size.cy==background_size_.cy) return;
        release_background();
        background_=CreateCompatibleDC(screen);
        background_bitmap_=CreateCompatibleBitmap(screen,size.cx,size.cy);
        if(background_&&background_bitmap_)
            original_bitmap_=SelectObject(background_,background_bitmap_);
        if(!original_bitmap_) {
            release_background();
            return;
        }
        background_size_=size;
        background_dirty_=true;
    }
    RECT client() const {RECT r{};GetClientRect(window_,&r);return r;}
    int right() const {return std::max(gutter+1,static_cast<int>(client().right)-14);}
    int width() const {return right()-gutter;}
    int bottom() const {return std::max(roll_top+row,static_cast<int>(client().bottom)-49);}
    int rows() const {return std::clamp((bottom()-roll_top)/row,1,128);}
    int pitch(int y) const {return std::clamp(bottom_pitch_+rows()-1-(y-roll_top)/row,0,127);}
    int ypos(int n) const {return roll_top+(bottom_pitch_+rows()-1-n)*row;}
    int xpos(Sample at) const {
        return gutter+static_cast<int>(std::clamp((double(at)-double(origin_))*width()/
                                                 double(std::max(visible_,Sample{1})),-1e6,1e6));
    }
    Sample sample(int x) const {
        return origin_+visible_*static_cast<Sample>(std::clamp(x-gutter,0,width()))/
            static_cast<Sample>(width());
    }
    void stop() {audio_.stop();audio_loop_={};audition_=false;invalidate(false);}
    void start_playback() {
        trace_.mark("playback_requested",static_cast<double>(cursor_));
        stop();
        const auto& recording=doc_->rec;
        if(cursor_>=recording.info.samples)cursor_=0;
        if(loop_&&(cursor_<loop_range_.first||cursor_>=loop_range_.second)) cursor_=loop_range_.first;
        audio_from_=cursor_;
        audio_to_=loop_?loop_range_.second:recording.info.samples;
        const auto samples=std::span(recording.pcm);
        const auto slice=[samples](Sample from,Sample to) {
            return samples.subspan(static_cast<std::size_t>(from),static_cast<std::size_t>(to-from));
        };
        if(loop_) {
            audio_.start(audio_from_==loop_range_.first?std::span<const short>{}:slice(audio_from_,audio_to_),
                         recording.info.sample_rate,slice(loop_range_.first,loop_range_.second));
            audio_loop_=loop_range_;
            trace_.mark("audio_loop_start_sample",static_cast<double>(audio_loop_.first));
            trace_.mark("audio_loop_end_sample",static_cast<double>(audio_loop_.second));
        } else {
            audio_.start(slice(audio_from_,audio_to_),recording.info.sample_rate);
        }
        trace_.mark("playback_queued",static_cast<double>(audio_from_));
        invalidate(false);
    }
    void play() {
        if(audio_.active() && !audition_) stop();
        else start_playback();
    }
    void audition(int key=-1) {
        stop();
        const int midi=key>=0?key:(selected_?doc_->notes[*selected_].midi:active_pitch_);
        const double hz=440*std::pow(2.0,(midi-69)/12.0);
        tone_.resize(11025);
        for(std::size_t i=0;i<tone_.size();++i) {
            const auto gain=std::min({double(i)/420.0,double(tone_.size()-i-1)/900.0,1.0});
            tone_[i]=static_cast<short>(5500*gain*std::sin(6.283185307179586*hz*double(i)/44100.0));
        }
        audio_.start(tone_,44100);
        audition_=true;
    }
    void audition_source() {
        if(!selected_) return;
        stop();
        const auto& note=doc_->notes[*selected_];
        const auto& rec=doc_->rec;
        audio_.start(std::span(rec.pcm).subspan(
            static_cast<std::size_t>(note.start_sample),static_cast<std::size_t>(note.end_sample-note.start_sample)),
            rec.info.sample_rate);
        audition_=true;
        status(L"Playing the selected portion of the recording.");
    }
    void seek(Sample at) {
        const bool was_playing=audio_.active() && !audition_;
        cursor_=at;
        if(was_playing) {
            if(loop_||cursor_<doc_->rec.info.samples) start_playback();
            else stop();
        }
        invalidate(false);
    }
    void seek_key(int direction) {
        if(!doc_||busy()) return;
        const auto step=Sample(doc_->rec.info.sample_rate/4);
        const auto total=doc_->rec.info.samples;
        seek(direction<0?(cursor_>step?cursor_-step:0):std::min(cursor_+step,total));
    }
    void loop_boundary(bool start) {
        if(!doc_||busy()) return;
        const bool playing=audio_.active()&&!audition_;
        const auto total=doc_->rec.info.samples;
        if(start) {
            loop_range_.first=std::min(cursor_,total-1);
            if(loop_range_.second<=loop_range_.first) loop_range_.second=total;
        } else {
            loop_range_.second=std::clamp(cursor_,Sample{1},total);
            if(loop_range_.first>=loop_range_.second) loop_range_.first=0;
        }
        loop_=true;
        if(playing) start_playback();
        const auto rate=doc_->rec.info.sample_rate;
        status(L"Loop from "+seconds(loop_range_.first,rate)+L" to "+seconds(loop_range_.second,rate)+L" seconds.");
        refresh();
    }
    void zoom(double factor) {
        const auto total=doc_->rec.info.samples;
        visible_=std::clamp(static_cast<Sample>(std::llround(double(visible_)*factor)),
                           std::min(total,Sample(doc_->rec.info.sample_rate/8)),total);
        origin_=std::min(cursor_>visible_/3?cursor_-visible_/3:0,total-visible_);
    }
    void fit_pitch() {
        if(doc_->notes.empty()) return;
        const auto [lo,hi]=std::minmax_element(doc_->notes.begin(),doc_->notes.end(),
            [](const Note& a,const Note& b){return a.midi<b.midi;});
        bottom_pitch_=std::clamp((lo->midi+hi->midi-rows()+1)/2,0,std::max(0,128-rows()));
        active_pitch_=lo->midi;
    }
    void select_adjacent(int direction) {
        if(doc_->notes.empty()) return;
        const auto last=doc_->notes.size()-1;
        if(!selected_) selected_=direction>0?0:last;
        else if(direction>0) selected_=std::min(*selected_+1,last);
        else if(*selected_>0) --*selected_;
        const auto& note=doc_->notes[*selected_];
        active_pitch_=note.midi;
        bottom_pitch_=std::clamp(
            std::clamp(bottom_pitch_,note.midi-rows()+1,note.midi),0,std::max(0,128-rows()));
        if(note.start_sample<origin_||note.start_sample>=origin_+visible_) {
            const auto total=doc_->rec.info.samples;
            origin_=std::min(note.start_sample,total-visible_);
        }
    }
    void transpose(int direction) {
        if(!selected_) return;
        auto note=doc_->notes[*selected_];
        note.midi=std::clamp(note.midi+direction,0,127);
        replace(*selected_,note);
        if(selected_) {
            active_pitch_=note.midi;
            bottom_pitch_=std::clamp(
                std::clamp(bottom_pitch_,note.midi-rows()+1,note.midi),0,std::max(0,128-rows()));
        }
        refresh();
    }
    void snapshot() {
        if(undo_.size()==48) undo_.erase(undo_.begin());
        undo_.push_back({doc_->notes,selected_,revision_});
        redo_.clear();
        selected_.reset();
        revision_=++next_revision_;
    }
    void history(std::vector<Revision>& from,std::vector<Revision>& to) {
        if(from.empty())return;
        to.push_back({std::move(doc_->notes),selected_,revision_});
        doc_->notes=std::move(from.back().notes);
        selected_=from.back().selection;
        revision_=from.back().id;
        from.pop_back();
        status(L"Edit history updated.");
    }
    void replace(std::size_t index,Note note) {
        if(note.start_sample>=note.end_sample || note.end_sample>doc_->rec.info.samples ||
           note.midi<0 || note.midi>127) {
            status(L"Use a start, end, and pitch within the recording.");
            return;
        }
        const auto old=doc_->notes[index];
        if(old.start_sample==note.start_sample && old.end_sample==note.end_sample && old.midi==note.midi)
            return;
        for(std::size_t i=0;i<doc_->notes.size();++i)
            if(i!=index && note.start_sample<doc_->notes[i].end_sample && note.end_sample>doc_->notes[i].start_sample) {
                status(L"The edit would overlap another note.");
                return;
            }
        if(old.midi!=note.midi) {
            note.deviation_cents=0;
            note.review=Review::none;
        }
        note.origin=Origin::edited;
        snapshot();
        auto& notes=doc_->notes;
        notes.erase(notes.begin()+static_cast<std::ptrdiff_t>(index));
        const auto it=std::lower_bound(notes.begin(),notes.end(),note.start_sample,
            [](const Note& n,Sample at){return n.start_sample<at;});
        selected_=static_cast<std::size_t>(it-notes.begin());
        notes.insert(it,note);
        trace_.mark("note_edit_committed");
        status(L"Note edited.");
    }
    void insert(Sample when,int midi) {
        const auto& notes=doc_->notes;
        if(notes.size()>=max_project_notes) {
            status(L"This project has reached the limit of 100,000 notes.");
            return;
        }
        const auto it=std::lower_bound(notes.begin(),notes.end(),when,
            [](const Note& n,Sample at){return n.start_sample<at;});
        const auto earliest=it==notes.begin()?Sample{0}:std::prev(it)->end_sample;
        const auto latest=it==notes.end()?doc_->rec.info.samples:it->start_sample;
        if(when<earliest || when>=latest) {
            status(L"Choose an empty time in the roll to add a note.");
            return;
        }
        const auto i=static_cast<std::size_t>(it-notes.begin());
        const auto end=std::min(latest,when+doc_->rec.info.sample_rate/5);
        snapshot();
        doc_->notes.insert(doc_->notes.begin()+static_cast<std::ptrdiff_t>(i),{when,end,midi,0,Review::none,Origin::edited});
        selected_=i;
        status(L"Note added. Drag it or its right edge to edit timing.");
    }
    template<class T> T field(int id) const {
        wchar_t buffer[64]{};
        GetWindowTextW(control(id),buffer,64);
        std::wistringstream in(buffer);
        in.imbue(std::locale::classic());
        T v{};
        wchar_t extra{};
        if(!(in>>v) || (in>>extra)) throw std::runtime_error("Enter a valid numeric note value.");
        return v;
    }
    void apply_fields() {
        if(!selected_) return;
        const double start=field<double>(start_edit), end=field<double>(end_edit);
        const auto rate=doc_->rec.info.sample_rate;
        if(!(start>=0&&end>start&&end*rate<=double(doc_->rec.info.samples)+0.5)) {
            status(L"Enter note times in seconds within the WAV.");
            return;
        }
        auto n=doc_->notes[*selected_];
        n.start_sample=Sample(std::llround(start*rate));n.end_sample=Sample(std::llround(end*rate));
        n.midi=field<int>(pitch_edit);
        replace(*selected_,n);
        if(selected_) {
            const auto& updated=doc_->notes[*selected_];
            active_pitch_=updated.midi;
            bottom_pitch_=std::clamp(std::clamp(bottom_pitch_,updated.midi-rows()+1,updated.midi),
                                     0,std::max(0,128-rows()));
        }
    }
    bool save_current(bool choose_path) {
        auto file=opened_path_;
        if(file.empty()||choose_path) {
            const auto chosen=dialog(window_,true,L"Save SoundTaker project",
                                     L"SoundTaker project (*.stk)\0*.stk\0\0",L"stk");
            if(!chosen) return false;
            file=*chosen;
        }
        save(file,*doc_);
        opened_path_=std::move(file);
        saved_revision_=revision_;
        status(L"Project saved.");
        refresh();
        return true;
    }
    bool confirm_leave() {
        if(!dirty()) return true;
        const auto choice=MessageBoxW(window_,
            L"Save changes to the current SoundTaker project?\n\nYes saves the project. No discards the changes. Cancel keeps editing.",
            L"Unsaved project changes",MB_ICONWARNING|MB_YESNOCANCEL|MB_DEFBUTTON3);
        return choice==IDNO || (choice==IDYES && save_current(false));
    }
    void open_async(fs::path file,bool project,std::optional<fs::path> replacement={}) {
        trace_.mark("open_begin");
        next_path_=project?file:fs::path{};
        relinking_=replacement.has_value();
        if(!project && !extension_is(file,L".wav")) {
            if(!extension_is(file,L".mp3") && !extension_is(file,L".mp4"))
                throw std::runtime_error("Choose a WAV, MP3, or MP4 recording.");
            probe_job_=std::async(std::launch::async,[file=std::move(file)] {
                return inspect_recording(file);
            });
            operation_=Operation::inspect_media;
            status(L"Finding audio tracks...");
            refresh();
            trace_.mark("open_acknowledged");
            return;
        }
        job_=std::async(std::launch::async,[project,file=std::move(file),replacement=std::move(replacement)] {
            if(project) return reopen(file,replacement);
            Project doc;
            doc.rec=read_wav(file);
            return doc;
        });
        operation_=Operation::open;
        status(L"Opening the recording...");
        refresh();
        trace_.mark("open_acknowledged");
    }
    void select_audio_track() {
        operation_=Operation::none;
        try {
            auto media=probe_job_.get();
            unsigned selected=1;
            if(media.tracks.size()>1) {
                std::vector<std::wstring> choices;
                for(const auto& track:media.tracks) {
                    auto label=L"Track "+std::to_wstring(choices.size()+1);
                    if(!track.language.empty() && track.language!="und") label+=L" ("+wide(track.language)+L")";
                    if(!track.codec.empty()) label+=L" - "+wide(track.codec);
                    if(track.channels) label+=L", "+std::to_wstring(track.channels)+
                        (track.channels==1?L" channel":L" channels");
                    choices.push_back(std::move(label));
                }
                selected=choose_menu(window_,control(open_wav),choices,L"Choose an audio track");
            }
            if(selected) {
                const auto track=media.tracks.at(selected-1);
                job_=std::async(std::launch::async,[media=std::move(media),track] {
                    Project doc;
                    doc.rec=import_recording(media,track);
                    return doc;
                });
                operation_=Operation::open;
                status(L"Decoding the audio track locally...");
            } else {
                status(L"Audio import canceled.");
            }
        } catch(const std::exception& error) {
            trace_.mark("operation_failed");
            show_error(error);
        }
        refresh();
        if(!busy() && GetActiveWindow()==window_) SetFocus(control(open_wav));
    }
    void offer_relink(const LinkedWavProblem& error) {
        const auto project=next_path_;
        const auto prompt=wide(error.what())+L"\n\n"+error.path.wstring()+
            L"\n\nLocate the original WAV? SoundTaker will verify it before opening the project.";
        status(wide(error.what()));
        if(MessageBoxW(window_,prompt.c_str(),L"Locate linked WAV",MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES)
            return;
        constexpr wchar_t wavfilter[]=L"PCM WAV (*.wav)\0*.wav\0\0";
        if(auto wav=dialog(window_,false,L"Locate the original WAV",wavfilter,nullptr))
            open_async(project,true,std::move(wav));
    }
    void add_control(int id,const wchar_t* kind,const wchar_t* name,DWORD style,DWORD ex=0) {
        ui_[id-open_wav]=CreateWindowExW(ex,kind,name,WS_CHILD|WS_VISIBLE|style,0,0,0,0,
            window_,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(control(id),WM_SETFONT,reinterpret_cast<WPARAM>(font_),TRUE);
    }
    int primary() const {
        if(!doc_) return open_wav;
        return doc_->notes.empty()?transcribe_wav:export_notes;
    }
    void refresh() {
        const bool ready=doc_&&!busy();
        if(busy()&&GetActiveWindow()==window_&&IsChild(window_,GetFocus())) SetFocus(window_);
        for(const auto& [id,name]:buttons) {
            (void)name;
            bool enabled=ready;
            if(id==open_wav || id==open_project || id==try_demo) enabled=!busy();
            if(id==undo_edit) enabled=ready&&!undo_.empty();
            if(id==redo_edit) enabled=ready&&!redo_.empty();
            if(id==apply_note||id==delete_note||id==hear_source) enabled=ready&&selected_.has_value();
            if(id==previous_note||id==next_note) enabled=ready&&!doc_->notes.empty();
            if(id==show_exports) enabled=ready&&!export_path_.empty();
            EnableWindow(control(id),enabled);
            InvalidateRect(control(id),nullptr,FALSE);
        }
        for(int id:{start_edit,end_edit,pitch_edit}) EnableWindow(control(id),ready&&selected_.has_value());
        std::wstring selection=L"No note selected";
        if(ready&&selected_) {
            const auto& n=doc_->notes[*selected_];
            SetWindowTextW(control(start_edit),seconds(n.start_sample,doc_->rec.info.sample_rate,6).c_str());
            SetWindowTextW(control(end_edit),seconds(n.end_sample,doc_->rec.info.sample_rate,6).c_str());
            SetWindowTextW(control(pitch_edit),std::to_wstring(n.midi).c_str());
            selection=L"Note "+std::to_wstring(*selected_+1)+L" of "+std::to_wstring(doc_->notes.size())+
                L" · "+wide(note_name(n.midi))+L" · "+seconds(n.start_sample,doc_->rec.info.sample_rate)+L" s";
            if(n.review!=Review::none) selection+=L" · Check pitch";
        } else for(int id:{start_edit,end_edit,pitch_edit}) SetWindowTextW(control(id),L"");
        live_.update(control(selection_text),selection,selection_label_);
        SetWindowTextW(control(toggle_loop),loop_?L"Loop on":L"Loop off");
        const auto max=doc_?doc_->rec.info.samples-visible_:0;
        SCROLLINFO slider{sizeof(slider),SIF_RANGE|SIF_POS,0,100000,0,
            max?static_cast<int>(origin_*100000/max):0,0};
        SetScrollInfo(control(time_scroll),SB_CTL,&slider,TRUE);
        EnableWindow(control(time_scroll),ready&&max!=0);
        const wchar_t* guide=busy()?L"Working on this device…":
            !doc_?L"1 / 3    Open a recording or try the demo":
            doc_->notes.empty()?L"2 / 3    Choose Transcribe to find the notes":
            L"3 / 3    Review the notes, then export MIDI";
        SetWindowTextW(control(guide_text),guide);
        std::wstring title=L"SoundTaker beta";
        if(doc_) title+=L" - "+(opened_path_.empty()?source_name(doc_->rec).filename().wstring():opened_path_.filename().wstring());
        if(dirty()) title+=L" *";
        SetWindowTextW(window_,title.c_str());
        InvalidateRect(control(toggle_loop),nullptr,FALSE);
        invalidate();
    }
public:
    explicit Editor(const fs::path& trace_path,bool unavailable_audio_once,bool cancel_capture_once)
        :trace_(trace_path),cancel_capture_once_(cancel_capture_once),audio_(unavailable_audio_once) {}
    ~Editor() {
        release_background();
        for(auto font:{font_,strong_,heading_,display_}) if(font) DeleteObject(font);
    }
    bool trace_enabled() const {return trace_.enabled();}
    void window_ready() {trace_.mark("window_ready");}
    void create(HWND window) {
        window_=window;
        const auto face=[](int size,int weight) {
            return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                               CLEARTYPE_QUALITY,0,L"Segoe UI");
        };
        font_=face(15,FW_NORMAL);
        strong_=face(14,FW_SEMIBOLD);
        heading_=face(19,FW_BOLD);
        display_=face(26,FW_SEMIBOLD);
        for(const auto& [id,title]:buttons) {
            if(id!=apply_note) add_control(id,L"BUTTON",title,BS_OWNERDRAW|WS_TABSTOP);
        }
        // Native accessibility takes an edit field's name from its preceding static label.
        add_control(start_label,L"STATIC",L"Start (seconds)",0);
        add_control(start_edit,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP);
        add_control(end_label,L"STATIC",L"End (seconds)",0);
        add_control(end_edit,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP);
        add_control(pitch_label,L"STATIC",L"MIDI pitch",0);
        add_control(pitch_edit,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP);
        add_control(apply_note,L"BUTTON",L"Apply",BS_OWNERDRAW|WS_TABSTOP);
        add_control(time_scroll,L"SCROLLBAR",L"Timeline",SBS_HORZ);
        add_control(status_text,L"STATIC",status_label_.c_str(),SS_ENDELLIPSIS);
        add_control(selection_text,L"STATIC",selection_label_.c_str(),SS_ENDELLIPSIS);
        add_control(guide_text,L"STATIC",L"",SS_RIGHT|SS_NOPREFIX);
        SendMessageW(control(guide_text),WM_SETFONT,reinterpret_cast<WPARAM>(strong_),TRUE);
        live_.register_label(control(status_text));
        live_.register_label(control(selection_text));
        SetTimer(window_,1,30,nullptr);
        refresh();
    }
    void destroy() const {
        KillTimer(window_,1);
        live_.clear(control(status_text));
        live_.clear(control(selection_text));
    }
    void layout() {
        const auto r=client();
        MoveWindow(control(guide_text),r.right-395,16,377,22,TRUE);
        // A shared left rail keeps all three tool rows aligned with the waveform.
        int x=gutter;
        const auto place=[&](int id,int y,int w,int gap=6) {
            MoveWindow(control(id),x,y,w,32,TRUE);
            x+=w+gap;
        };
        place(open_wav,53,103); place(open_project,53,110); place(try_demo,53,88,17);
        place(transcribe_wav,53,107,17);
        place(save_project,53,109); place(save_as,53,78,17);
        place(export_notes,53,83); place(show_exports,53,150);
        x=gutter;
        place(play_wav,94,71); place(stop_wav,94,68); place(toggle_loop,94,84,17);
        place(previous_note,94,113); place(next_note,94,95);
        place(hear_source,94,105); place(audition_note,94,90,17);
        place(zoom_out,94,93); place(zoom_in,94,87);
        x=gutter;
        place(undo_edit,147,65); place(redo_edit,147,65,17);
        place(add_note,147,59); place(delete_note,147,70,17);
        for(const auto& [l,e]:std::array<std::pair<int,int>,3>{{
            {start_label,start_edit},{end_label,end_edit},{pitch_label,pitch_edit}}}) {
            const int w=e==pitch_edit?85:110;
            MoveWindow(control(l),x,129,w,20,TRUE);
            field_boxes_[e-start_edit]={x,148,x+w,179};
            MoveWindow(control(e),x+2,153,w-4,22,TRUE);
            SendMessageW(control(e),EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(5,3));
            x+=w+8;
        }
        place(apply_note,147,68,14);
        MoveWindow(control(selection_text),x,153,std::max(1L,r.right-x-10),24,TRUE);
        MoveWindow(control(time_scroll),gutter,r.bottom-42,width(),16,TRUE);
        MoveWindow(control(status_text),12,r.bottom-23,std::max(1L,r.right-24),20,TRUE);
        invalidate();
    }
    void command(int id) {
        constexpr wchar_t mediafilter[]=L"Supported audio and video (*.wav; *.mp3; *.mp4)\0*.wav;*.mp3;*.mp4\0"
            L"PCM WAV (*.wav)\0*.wav\0MP3 audio (*.mp3)\0*.mp3\0MP4 video or audio (*.mp4)\0*.mp4\0\0";
        constexpr wchar_t projectfilter[]=L"SoundTaker project (*.stk)\0*.stk\0\0";
        if(id==try_demo) {
            if(busy()||!confirm_leave()) return;
            stop();
            next_path_.clear();
            relinking_=false;
            job_=std::async(std::launch::async,example_project);
            operation_=Operation::open;
            status(L"Preparing the demo melody...");
            refresh();
            return;
        }
        if(id==open_wav||id==open_project) {
            if(busy()) return;
            const bool project=id==open_project;
            const auto file=dialog(window_,false,project?L"Open SoundTaker project":L"Open audio or video",
                                   project?projectfilter:mediafilter,nullptr);
            if(!file||!confirm_leave())return;
            stop();
            open_async(*file,project);
            return;
        }
        if(!doc_||busy())return;
        switch(id) {
        case save_project: save_current(false); break;
        case save_as: save_current(true); break;
        case export_notes: {
            std::vector<std::wstring> formats;
            for(const auto& item:export_choices) formats.emplace_back(item.name);
            const auto selected=choose_menu(window_,control(export_notes),formats);
            if(!selected) break;
            const auto& choice=export_choices.at(selected-1);
            const bool folder=choice.format==DesktopExport::all_notes;
            const auto stem=source_name(doc_->rec).stem().wstring();
            const auto suggested=folder?stem+L"-notes":stem+L"."+choice.extension;
            const auto target=dialog(window_,true,folder?L"Name a new folder for the note exports":choice.name,
                                     choice.filter,choice.extension,suggested);
            if(!target) break;
            if(choice.extension && !extension_is(*target,(L"."+std::wstring(choice.extension)).c_str()))
                throw std::runtime_error("Use the filename extension shown for the selected export format.");
            pending_export_path_=fs::absolute(*target);
            pending_export_directory_=folder;
            const bool replace=!folder&&fs::is_regular_file(pending_export_path_);
            stop();
            trace_.mark("export_begin");
            job_=std::async(std::launch::async,[out=pending_export_path_,format=choice.format,
                source=doc_->rec.path,stamp=doc_->rec.stamp,label=source_name(doc_->rec),
                info=doc_->rec.info,settings=doc_->settings,notes=doc_->notes,replace] {
                write_desktop_export(out,format,source,stamp,label,info,settings,notes,replace);
                return Project{};
            });
            operation_=Operation::export_notes;
            status(L"Writing "+pending_export_path_.filename().wstring()+L"...");
            break;
        }
        case show_exports:
            if(!export_path_.empty() && reinterpret_cast<INT_PTR>(
                ShellExecuteW(window_,L"open",export_path_.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
                throw std::runtime_error("Windows could not open the export folder.");
            break;
        case transcribe_wav: {
            if(!doc_->notes.empty() && MessageBoxW(window_,L"Create a new draft over the current notes? Undo restores them.",
                L"SoundTaker",MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
            stop();
            trace_.mark("transcribe_begin");
            job_=std::async(std::launch::async,[file=doc_->rec.path,settings=doc_->settings,stamp=doc_->rec.stamp] {
                if(wav_stamp(file)!=stamp)
                    throw std::runtime_error("The source WAV changed. Reopen it before transcribing.");
                WavReader input(file);
                Project result;
                result.notes=transcribe(input,settings);
                if(wav_stamp(file)!=stamp)
                    throw std::runtime_error("The source WAV changed during analysis.");
                return result;
            });
            operation_=Operation::transcribe;
            status(L"Transcribing the recording locally...");
            break;
        }
        case play_wav: play(); break;
        case stop_wav: trace_.mark("playback_stop"); stop(); break;
        case toggle_loop:
            if(!loop_ && loop_range_.first>=loop_range_.second)loop_range_={0,doc_->rec.info.samples};
            loop_=!loop_;
            stop();
            status(loop_?L"Loop enabled. Shift-drag the waveform or use Ctrl+[ and Ctrl+] to set the range.":L"Loop disabled.");
            break;
        case audition_note: audition(); break;
        case hear_source: audition_source(); break;
        case zoom_out: zoom(1.8); break;
        case zoom_in: zoom(.55); break;
        case undo_edit: history(undo_,redo_); break;
        case redo_edit: history(redo_,undo_); break;
        case add_note: insert(cursor_,active_pitch_); break;
        case delete_note:
            if(selected_) {
                const auto before=*selected_;
                snapshot();
                doc_->notes.erase(doc_->notes.begin()+static_cast<std::ptrdiff_t>(before));
                status(L"Note deleted.");
            }
            break;
        case apply_note: apply_fields(); break;
        case previous_note: select_adjacent(-1); break;
        case next_note: select_adjacent(1); break;
        default: return;
        }
        refresh();
        if(operation_==Operation::export_notes) trace_.mark("export_acknowledged");
        if(operation_==Operation::transcribe) trace_.mark("transcribe_acknowledged");
    }
    void tick() {
        if(operation_==Operation::inspect_media) {
            if(probe_job_.wait_for(std::chrono::seconds(0))==std::future_status::ready)
                select_audio_track();
            return;
        }
        if(busy() && job_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            const auto completed=std::exchange(operation_,Operation::none);
            int focus_after=0;
            try {
                auto result=job_.get();
                if(completed==Operation::export_notes) {
                    export_path_=pending_export_directory_?pending_export_path_:pending_export_path_.parent_path();
                    status(L"Exported "+pending_export_path_.filename().wstring()+L". Use Open export folder to view it.");
                    focus_after=show_exports;
                    trace_.mark("export_ready");
                } else if(completed==Operation::transcribe) {
                    snapshot();
                    doc_->notes=std::move(result.notes);
                    fit_pitch();
                    const auto count=doc_->notes.size();
                    if(count==0)
                        status(L"No notes detected. Try an isolated melody or double-click the roll to add a note.");
                    else
                        status(L"Draft ready. "+std::to_wstring(count)+(count==1?L" note.":L" notes.")+
                               L" Select a note to review it, or choose Export.");
                    focus_after=doc_->notes.empty()?play_wav:next_note;
                    trace_.mark("draft_ready",static_cast<double>(doc_->notes.size()));
                } else {
                    doc_=std::move(result);
                    opened_path_=next_path_;
                    saved_revision_=next_revision_=0;
                    if(relinking_) revision_=++next_revision_;
                    else revision_=0;
                    relinking_=false;
                    undo_.clear();
                    redo_.clear();
                    selected_.reset();
                    export_path_.clear();
                    loop_=false;
                    loop_range_={};
                    origin_=cursor_=0;
                    visible_=doc_->rec.info.samples;
                    fit_pitch();
                    status(opened_path_.empty()?L"Audio opened ("+channel_label(doc_->rec.info)+
                        L"). Select Transcribe to create a draft.":
                        dirty()?L"Project opened with the original WAV. Save to keep its new location.":L"Project opened.");
                    focus_after=opened_path_.empty()?transcribe_wav:play_wav;
                    trace_.mark("recording_ready",static_cast<double>(doc_->rec.info.samples));
                }
            } catch(const LinkedWavProblem& error) {trace_.mark("linked_wav_error");offer_relink(error);}
              catch(const std::exception& error) {
                trace_.mark("operation_failed");
                if(completed==Operation::export_notes) {
                    focus_after=export_notes;
                    auto explanation=dynamic_cast<const std::ios_base::failure*>(&error)
                        ?std::string("Could not finish writing the export.")
                        :std::string(error.what());
                    explanation+=" Choose a writable destination and try again.";
                    const auto retry=std::runtime_error(explanation);
                    show_error(retry);
                } else {
                    focus_after=completed==Operation::transcribe?transcribe_wav:open_wav;
                    show_error(error);
                }
            }
            refresh();
            if(focus_after&&GetActiveWindow()==window_&&(!GetFocus()||GetFocus()==window_))
                SetFocus(control(focus_after));
        }
        if(!audio_.active()||!doc_)return;
        if(audio_.done()) {
            if(!audition_)cursor_=audio_to_;
            stop();
        } else if(!audition_) {
            const auto played=audio_.position(doc_->rec.info.sample_rate);
            if(played) {
                const auto first=audio_to_-audio_from_;
                if(audio_loop_.first<audio_loop_.second&&*played>=first) {
                    cursor_=audio_loop_.first+(*played-first)%(audio_loop_.second-audio_loop_.first);
                } else {
                    cursor_=audio_from_+std::min(*played,first);
                }
                invalidate(false);
            }
        }
    }
    bool closing() {
        if(busy()) {
            status(L"Wait for the current operation to finish before closing.");
            return false;
        }
        return confirm_leave();
    }
    void show_error(const std::exception& error) {
        const auto text=wide(error.what());
        status(text);
        MessageBoxW(window_,text.c_str(),L"SoundTaker",MB_OK|MB_ICONERROR);
    }


    void button(const DRAWITEMSTRUCT& item) const {
        const bool disabled=(item.itemState&ODS_DISABLED)!=0;
        const bool emphasized=int(item.CtlID)==primary();
        const bool loop=item.CtlID==toggle_loop&&loop_;
        const bool pressed=(item.itemState&ODS_SELECTED)!=0;
        const auto color=disabled?RGB(22,32,45):emphasized?(pressed?RGB(85,190,165):accent):
                         pressed?RGB(46,75,89):loop?RGB(28,64,63):tile;
        const auto dc=item.hDC;
        fill(dc,item.rcItem,base);
        const auto oldPen=SelectObject(dc,GetStockObject(DC_PEN));
        const auto oldBrush=SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCPenColor(dc,disabled?grid:emphasized||loop?accent:RGB(63,84,104));
        SetDCBrushColor(dc,color);
        RoundRect(dc,0,0,item.rcItem.right,item.rcItem.bottom,10,10);
        SelectObject(dc,oldPen);SelectObject(dc,oldBrush);
        wchar_t name[64]{};
        GetWindowTextW(item.hwndItem,name,64);
        const auto before=SelectObject(item.hDC,strong_);
        label(item.hDC,name,item.rcItem,disabled?RGB(140,158,177):emphasized?base:loop?accent:ink,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
        if((item.itemState&ODS_FOCUS)!=0) {
            auto r=item.rcItem;
            InflateRect(&r,-4,-4);
            DrawFocusRect(item.hDC,&r);
        }
        SelectObject(item.hDC,before);
    }
    HBRUSH static_brush(HDC dc,int id) const {
        const bool edit=id==start_edit||id==end_edit||id==pitch_edit;
        const auto bg=edit?tile:base;
        SetTextColor(dc,edit?ink:id==guide_text?accent:id==selection_text&&selected_?hot:sub);
        SetBkColor(dc,bg);
        SetDCBrushColor(dc,bg);
        return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    }
    void draw(HDC dc,RECT r) const {
        fill(dc,r,base);
        const auto normal=SelectObject(dc,heading_);
        for(int i=0;i<5;++i) {
            constexpr int heights[]{4,9,14,8,4};
            fill(dc,{17+5*i,25-heights[i],20+5*i,25+heights[i]},accent);
        }
        label(dc,L"SoundTaker",{49,4,168,44},ink);
        SelectObject(dc,font_);
        stroke(dc,grid,174,15,174,35);
        const auto name=doc_?source_name(doc_->rec).filename().wstring():L"Audio to MIDI";
        label(dc,name,{190,5,r.right-400,45},sub);
        stroke(dc,grid,12,45,r.right-12,45);
        SelectObject(dc,strong_);
        label(dc,L"File",{17,53,76,85},sub);
        label(dc,L"Listen",{17,94,76,126},sub);
        label(dc,L"Edit",{17,147,76,179},sub);
        for(auto box:field_boxes_) {
            fill(dc,box,RGB(67,87,109));
            InflateRect(&box,-1,-1);
            fill(dc,box,tile);
        }
        stroke(dc,grid,12,187,r.right-12,187);
        SelectObject(dc,normal);
        if(!doc_) {
            const int y=std::max(wave_top+6,(int(r.bottom)+wave_top-249)/2);
            const int left=(r.right-840)/2;
            SelectObject(dc,display_);
            label(dc,L"Turn a solo melody into MIDI",{left,y,left+820,y+37},ink);
            SelectObject(dc,normal);
            label(dc,L"Choose Open audio for a recording with one note at a time. No file handy? Choose Try demo.",
                  {left,y+40,left+830,y+65},sub);
            const wchar_t* titles[]{L"1    Open audio",L"2    Transcribe",L"3    Review and export"};
            const wchar_t* first[]{L"Start with a WAV or the demo.",L"Find notes in the recording.",L"Click a note to check its pitch."};
            const wchar_t* second[]{L"MP3 and MP4 require FFmpeg.",L"Each block is one note.",L"Choose Export to save MIDI."};
            for(int i=0;i<3;++i) {
                const int x=left+i*286;
                stroke(dc,i==0?accent:grid,x,y+87,x+263,y+87);
                SelectObject(dc,heading_);
                label(dc,titles[i],{x,y+99,x+270,y+128},i==0?accent:ink);
                SelectObject(dc,normal);
                label(dc,first[i],{x,y+131,x+270,y+156},sub);
                label(dc,second[i],{x,y+155,x+270,y+180},sub);
            }
            return;
        }
        const auto& rec=doc_->rec;
        fill(dc,{gutter,wave_top,right(),roll_top},tile);
        label(dc,L"Audio",{12,wave_top,gutter,wave_top+24},sub);
        label(dc,channel_label(rec.info),{12,wave_top+20,gutter-3,wave_top+43},sub);
        const int center=wave_top+60;
        stroke(dc,grid,gutter,center,right(),center);
        const auto pen=SelectObject(dc,GetStockObject(DC_PEN));
        SetDCPenColor(dc,accent);
        for(int x=gutter;x<right();++x) {
            auto first=static_cast<std::size_t>(sample(x));
            const auto end=static_cast<std::size_t>(std::min(rec.info.samples,std::max(sample(x+1),Sample(first)+1)));
            short low=0,high=0;
            while(first<end) {
                if(first%peak_span==0 && end-first>=peak_span) {
                    const auto [a,b]=rec.peaks[first/peak_span];
                    low=std::min(low,a);high=std::max(high,b);first+=peak_span;
                } else {
                    low=std::min(low,rec.pcm[first]);high=std::max(high,rec.pcm[first]);++first;
                }
            }
            MoveToEx(dc,x,center-int(high)*46/32768,nullptr);
            LineTo(dc,x,center-int(low)*46/32768+1);
        }
        SelectObject(dc,pen);
        for(int i=0;i<rows();++i) {
            const int midi=bottom_pitch_+i;
            if(midi>127) break;
            const int y=ypos(midi), chroma=midi%12;
            const bool black=chroma==1||chroma==3||chroma==6||chroma==8||chroma==10;
            fill(dc,{gutter,y,right(),y+row},black?base:tile);
            const bool active=selected_&&doc_->notes[*selected_].midi==midi;
            fill(dc,{12,y,gutter-2,y+row},RGB(161,178,192));
            fill(dc,{12,y,gutter-2,y+row-1},RGB(211,222,231));
            const int edge=black?gutter-14:gutter-2;
            fill(dc,{12,y,edge,y+row-1},active?hot:black?tile:RGB(211,222,231));
            stroke(dc,grid,gutter,y,right(),y);
            label(dc,wide(note_name(midi)),{17,y,edge-4,y+row},black&&!active?ink:base,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        }
        const std::array<double,13> sizes{.05,.1,.2,.5,1,2,5,10,20,60,120,300,600};
        const auto threshold=double(visible_)*90/(width()*double(rec.info.sample_rate));
        const auto it=std::lower_bound(sizes.begin(),sizes.end(),threshold);
        const auto step=static_cast<Sample>((it==sizes.end()?sizes.back():*it)*rec.info.sample_rate);
        for(auto tick=((origin_+step-1)/step)*step;tick<=origin_+visible_;tick+=step) {
            const auto x=xpos(tick);
            stroke(dc,grid,x,roll_top,x,bottom());
            if(x+84<=right())
                label(dc,seconds(tick,rec.info.sample_rate,step<rec.info.sample_rate?2:0)+L" s",
                      {x+3,wave_top,x+84,wave_top+20},sub);
        }
        if(loop_||drag_==Drag::loop) {
            for(const auto edge:{loop_range_.first,loop_range_.second})
                if(edge>=origin_&&edge<=origin_+visible_)
                    stroke(dc,hot,xpos(edge),wave_top+20,xpos(edge),roll_top);
        }
        std::array<int,128> rightmost{};
        const auto draw_note=[&](const Note& n,bool current) {
            if(n.end_sample<origin_||n.start_sample>origin_+visible_||
               n.midi<bottom_pitch_||n.midi>=bottom_pitch_+rows()) return;
            const int x=std::clamp(xpos(n.start_sample),gutter,right());
            const int hi=std::clamp(std::max(x+2,xpos(n.end_sample)),gutter,right());
            // At overview zoom, many consecutive attacks can occupy the same pixels.
            // Draw those accent-only spans once per pitch, then paint selection on top.
            int first=x;
            if(!current&&hi-x<=4) {
                first=std::max(first,rightmost[static_cast<std::size_t>(n.midi)]);
                if(first>=hi) return;
                rightmost[static_cast<std::size_t>(n.midi)]=hi;
            }
            const int y=ypos(n.midi);
            // Keep adjacent strikes of a repeated pitch visually distinct.
            const int end=hi-x>4?hi-1:hi;
            fill(dc,{first,y+2,end,y+row-2},current?hot:accent);
            if(n.review!=Review::none&&hi-x>4)
                fill(dc,{end-3,y+3,end-1,y+row-3},base);
            if(hi-x>27)label(dc,wide(note_name(n.midi)),{x+3,y,hi,y+row},base);
        };
        const auto& notes=doc_->notes;
        const auto first=std::lower_bound(notes.begin(),notes.end(),origin_,
            [](const Note& note,Sample at){return note.end_sample<at;});
        for(auto note=first;note!=notes.end()&&note->start_sample<=origin_+visible_;++note) {
            if(!selected_||std::size_t(note-notes.begin())!=*selected_) draw_note(*note,false);
        }
        if(selected_)
            draw_note(drag_==Drag::move||drag_==Drag::resize?preview_:notes[*selected_],true);
    }
    std::optional<Sample> draw_playhead(HDC dc) const {
        if(!doc_) return {};
        const auto cursor=drag_==Drag::seek?seek_preview_:cursor_;
        if(cursor<origin_||cursor>origin_+visible_) return {};
        stroke(dc,hot,xpos(cursor),wave_top+20,xpos(cursor),bottom());
        return cursor;
    }
    void print_client(HDC dc) const {
        const int saved=SaveDC(dc);
        SelectObject(dc,font_);
        draw(dc,client());
        draw_playhead(dc);
        RestoreDC(dc,saved);
    }
    void paint() const {
        const auto started=trace_.enabled()?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        PAINTSTRUCT ps{};
        const auto screen=BeginPaint(window_,&ps);
        const auto r=client();
        prepare_background(screen,r);
        if(background_) {
            if(background_dirty_) {
                const auto old_font=SelectObject(background_,font_);
                draw(background_,r);
                SelectObject(background_,old_font);
                background_dirty_=false;
            }
            BitBlt(screen,0,0,r.right,r.bottom,background_,0,0,SRCCOPY);
        } else {
            const auto old_font=SelectObject(screen,font_);
            draw(screen,r);
            SelectObject(screen,old_font);
        }
        const auto painted=draw_playhead(screen);
        EndPaint(window_,&ps);
        if(trace_.enabled()) {
            const auto spent=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started);
            trace_.mark(audio_.active()?"paint_during_playback_ms":"paint_ms",spent.count());
            if(painted&&audio_.active()&&!audition_&&drag_!=Drag::seek)
                trace_.mark("playhead_drawn_sample",static_cast<double>(*painted));
        }
    }
    void mouse_down(int x,int y,WPARAM keys) {
        if(!doc_||busy()||x>right()||y<wave_top||y>=bottom())return;
        if(x<gutter) {
            if(x>=12 && y>=roll_top && y<roll_top+rows()*row) audition(pitch(y));
            return;
        }
        SetFocus(window_);
        anchor_=sample(x);
        if(y<roll_top) {
            if(keys&MK_SHIFT) {prior_loop_range_=loop_range_;drag_=Drag::loop;loop_range_={anchor_,anchor_};}
            else {drag_=Drag::seek;seek_preview_=anchor_;}
        } else {
            active_pitch_=pitch(y);
            selected_.reset();
            // The notes are disjoint and sorted. Limit hit testing to the click
            // neighborhood and prefer a visible note over its neighbor's margin.
            const auto& notes=doc_->notes;
            auto it=std::lower_bound(notes.begin(),notes.end(),sample(x-5),
                [](const Note& note,Sample at){return note.end_sample<at;});
            for(;it!=notes.end() && xpos(it->start_sample)<=x+2;++it) {
                if(it->midi!=active_pitch_) continue;
                const int left=xpos(it->start_sample), right_edge=xpos(it->end_sample);
                if(x>std::max(right_edge,left+3)+2) continue;
                const bool inside=x>=left && x<right_edge;
                if(!selected_ || inside) selected_=static_cast<std::size_t>(it-notes.begin());
                if(inside) break;
            }
            if(selected_) {
                preview_=notes[*selected_];
                const int edge=xpos(preview_.end_sample);
                drag_=x>=edge-5 && edge-xpos(preview_.start_sample)>8 ? Drag::resize : Drag::move;
            } else seek(anchor_);
        }
        if(drag_!=Drag::none)SetCapture(window_);
        refresh();
    }
    void mouse_move(int x,int y) {
        if(!doc_||drag_==Drag::none)return;
        const auto at=sample(x);
        if(drag_==Drag::seek) seek_preview_=at;
        else if(drag_==Drag::loop) loop_range_={std::min(at,anchor_),std::max(at,anchor_)};
        else if(selected_) {
            const auto& n=doc_->notes[*selected_];
            if(drag_==Drag::resize)
                preview_.end_sample=std::clamp(at,n.start_sample+1,doc_->rec.info.samples);
            else {
                const auto length=n.end_sample-n.start_sample;
                const auto proposed=static_cast<std::int64_t>(n.start_sample)+
                    static_cast<std::int64_t>(at)-static_cast<std::int64_t>(anchor_);
                preview_.start_sample=static_cast<Sample>(std::clamp(proposed,std::int64_t{0},
                    static_cast<std::int64_t>(doc_->rec.info.samples-length)));
                preview_.end_sample=preview_.start_sample+length;
                preview_.midi=pitch(y);
            }
        }
        if(cancel_capture_once_&&GetCapture()==window_) {
            cancel_capture_once_=false;
            // Exercise Windows' real WM_CAPTURECHANGED before a drag can commit.
            ReleaseCapture();
            return;
        }
        invalidate(drag_!=Drag::seek);
    }
    void mouse_up(int x,int y) {
        if(drag_==Drag::none)return;
        mouse_move(x,y);
        const auto last=std::exchange(drag_,Drag::none);
        if(GetCapture()==window_)ReleaseCapture();
        if(last==Drag::seek) seek(seek_preview_);
        else if(selected_&&(last==Drag::move||last==Drag::resize)) replace(*selected_,preview_);
        else if(last==Drag::loop&&loop_range_.first<loop_range_.second) {
            stop();loop_=true;cursor_=loop_range_.first;
            status(L"Loop range selected.");
        } else if(last==Drag::loop) loop_range_=prior_loop_range_;
        refresh();
    }
    void cancel_drag() {
        if(drag_==Drag::none) return;
        trace_.mark("drag_canceled",static_cast<double>(drag_));
        if(drag_==Drag::loop) loop_range_=prior_loop_range_;
        drag_=Drag::none;
        invalidate();
    }
    void double_click(int x,int y) {
        if(!doc_||busy()||x<gutter||x>right()||y<roll_top||y>=bottom())return;
        drag_=Drag::none;
        if(GetCapture()==window_) ReleaseCapture();
        if(!selected_) insert(sample(x),pitch(y));
        refresh();
    }
    void scroll_pitch(int amount) {
        bottom_pitch_=std::clamp(bottom_pitch_+3*amount,0,std::max(0,128-rows()));
        invalidate();
    }
    void scroll_time(int action) {
        if(!doc_||doc_->rec.info.samples==visible_)return;
        const auto maximum=doc_->rec.info.samples-visible_;
        SCROLLINFO position{};
        position.cbSize=sizeof(position);
        position.fMask=SIF_ALL;
        GetScrollInfo(control(time_scroll),SB_CTL,&position);
        auto next=position.nPos;
        const int step=std::max(1,static_cast<int>(10000.0*double(visible_)/double(maximum)));
        switch(action) {
        case SB_LINELEFT:next-=step;break;
        case SB_LINERIGHT:next+=step;break;
        case SB_PAGELEFT:next-=8*step;break;
        case SB_PAGERIGHT:next+=8*step;break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:next=position.nTrackPos;break;
        case SB_LEFT:next=0;break;
        case SB_RIGHT:next=100000;break;
        default:return;
        }
        origin_=maximum*static_cast<Sample>(std::clamp(next,0,100000))/100000;
        refresh();
    }
    void launch_file(fs::path path) {
        if(path.empty())return;
        const bool project=extension_is(path,L".stk");
        open_async(std::move(path),project);
    }
    bool shortcut(WPARAM key,HWND target) {
        if(key==VK_RETURN&&target&&IsChild(window_,target)) {
            const int id=GetDlgCtrlID(target);
            if(id>=start_edit&&id<=pitch_edit) {command(apply_note);return true;}
            for(const auto& entry:buttons) if(id==entry.first&&IsWindowEnabled(target)) {
                command(id);
                return true;
            }
        }
        if(GetKeyState(VK_CONTROL)>=0) return false;
        if(key=='O') {command(GetKeyState(VK_SHIFT)<0?open_project:open_wav);return true;}
        if(key=='S') {command(GetKeyState(VK_SHIFT)<0?save_as:save_project);return true;}
        if(key=='E') {command(export_notes);return true;}
        if(target==control(start_edit)||target==control(end_edit)||target==control(pitch_edit)) return false;
        switch(key) {
        case 'Z': command(undo_edit); return true;
        case 'Y': command(redo_edit); return true;
        case VK_LEFT: command(previous_note); return true;
        case VK_RIGHT: command(next_note); return true;
        case VK_PRIOR: seek_key(-1); return true;
        case VK_NEXT: seek_key(1); return true;
        case VK_OEM_4: loop_boundary(true); return true;
        case VK_OEM_6: loop_boundary(false); return true;
        case VK_UP: case VK_DOWN:
            if(doc_&&!busy()) transpose(key==VK_UP?1:-1);
            return true;
        default: return false;
        }
    }
};

LRESULT CALLBACK window_proc(HWND window,UINT message,WPARAM wparam,LPARAM lparam) {
    auto editor=reinterpret_cast<Editor*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(message==WM_NCCREATE) {
        editor=static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(editor));
    }
    if(!editor)return DefWindowProcW(window,message,wparam,lparam);
    try {
        switch(message) {
        case WM_CREATE:editor->create(window);return 0;
        case WM_SIZE:editor->layout();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:editor->paint();return 0;
        case WM_PRINTCLIENT:editor->print_client(reinterpret_cast<HDC>(wparam));return 0;
        case WM_TIMER:editor->tick();return 0;
        case WM_DRAWITEM:editor->button(*reinterpret_cast<DRAWITEMSTRUCT*>(lparam));return TRUE;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<LRESULT>(editor->static_brush(reinterpret_cast<HDC>(wparam),
                GetDlgCtrlID(reinterpret_cast<HWND>(lparam))));
        case WM_COMMAND:
            if(HIWORD(wparam)==BN_CLICKED)editor->command(LOWORD(wparam));
            return 0;
        case WM_LBUTTONDOWN:editor->mouse_down(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam),wparam);return 0;
        case WM_MOUSEMOVE:editor->mouse_move(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam));return 0;
        case WM_LBUTTONUP:editor->mouse_up(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam));return 0;
        case WM_CAPTURECHANGED:editor->cancel_drag();return 0;
        case WM_CANCELMODE:editor->cancel_drag();return DefWindowProcW(window,message,wparam,lparam);
        case WM_LBUTTONDBLCLK:editor->double_click(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam));return 0;
        case WM_MOUSEWHEEL:editor->scroll_pitch(GET_WHEEL_DELTA_WPARAM(wparam)/WHEEL_DELTA);return 0;
        case WM_HSCROLL:editor->scroll_time(LOWORD(wparam));return 0;
        case WM_KEYDOWN:
            switch(wparam) {
            case VK_SPACE:editor->command(play_wav);return 0;
            case VK_DELETE:editor->command(delete_note);return 0;
            case VK_INSERT:editor->command(add_note);return 0;
            default:break;
            }
            break;
        case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize={1030,500};return 0;
        case WM_CLOSE:if(editor->closing())DestroyWindow(window);return 0;
        case WM_DESTROY:editor->destroy();PostQuitMessage(0);return 0;
        default:break;
        }
    } catch(const std::exception& error){editor->show_error(error);return 0;}
    return DefWindowProcW(window,message,wparam,lparam);
}

int verify_workflow(const fs::path& wav,const fs::path& folder) {
    if(!fs::create_directory(folder))return 2;
    Project doc;
    doc.rec=read_wav(wav);
    WavReader reader(wav);
    doc.notes=transcribe(reader,doc.settings);
    if(doc.notes.empty())return 3;
    auto& edit=doc.notes.front();
    edit.midi+=edit.midi<127?1:-1;
    edit.review=Review::none;
    edit.deviation_cents=0;
    edit.origin=Origin::edited;
    const auto path=folder/"verification.stk";
    save(path,doc);
    const auto loaded=reopen(path);
    if(loaded.notes.size()!=doc.notes.size()||loaded.notes.front().midi!=edit.midi||
       loaded.notes.front().start_sample!=edit.start_sample||loaded.notes.front().end_sample!=edit.end_sample||
       loaded.notes.front().origin!=Origin::edited)return 4;
    write_project_exports(folder/"exports",loaded);
    return 0;
}

int verify_media_workflow(const fs::path& media,const fs::path& folder,unsigned track) {
    if(!fs::create_directory(folder)) return 2;
    try {
        const auto inspected=inspect_recording(media);
        if(track>=inspected.tracks.size()) throw std::runtime_error("Audio track is out of range.");
        Project doc;
        doc.rec=import_recording(inspected,inspected.tracks[track]);
        WavReader reader(doc.rec.path);
        doc.notes=transcribe(reader,doc.settings);
        const auto project=folder/"verification.stk";
        save(project,doc);
        const auto loaded=reopen(project);
        if(loaded.rec.fingerprint!=doc.rec.fingerprint || loaded.rec.imported_from!=media.filename() ||
           loaded.notes.size()!=doc.notes.size()) return 4;
        write_project_exports(folder/"all-notes",loaded);
        const std::array names{"notes.mid","audacity-labels.txt","notes.csv","source.wav","notes.json","notes.mmp"};
        std::size_t index=0;
        for(const auto& choice:export_choices) {
            if(choice.format==DesktopExport::all_notes) continue;
            write_desktop_export(folder/names.at(index++),choice.format,loaded.rec.path,loaded.rec.stamp,
                                 source_name(loaded.rec),loaded.rec.info,loaded.settings,loaded.notes,false);
        }
        return 0;
    } catch(const std::exception& error) {
        std::ofstream log(folder/"error.txt");
        log<<error.what()<<'\n';
        return 5;
    }
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    int count{};
    fs::path open,trace_path;
    bool unavailable_audio_once=false;
    bool cancel_capture_once=false;
    if(auto args=CommandLineToArgvW(GetCommandLineW(),&count)) {
        if(count==5&&std::wstring_view(args[1])==L"--verify-media") {
            const fs::path media(args[2]),out(args[3]);
            const std::wstring track(args[4]);
            LocalFree(args);
            try{return verify_media_workflow(media,out,static_cast<unsigned>(std::stoul(track)));}
            catch(...){return 5;}
        }
        if(count==4&&std::wstring_view(args[1])==L"--verify-workflow") {
            const fs::path wav(args[2]), out(args[3]);
            LocalFree(args);
            try{return verify_workflow(wav,out);}catch(...){return 5;}
        }
        if((count==3||count==4)&&std::wstring_view(args[1])==L"--qa-trace") {
            trace_path=args[2];
            if(count==4) open=args[3];
        } else if(count==5&&std::wstring_view(args[1])==L"--qa-trace") {
            const std::wstring_view diagnostic=args[3];
            unavailable_audio_once=diagnostic==L"--unavailable-audio-once";
            cancel_capture_once=diagnostic==L"--cancel-first-capture";
            if(unavailable_audio_once||cancel_capture_once) {
                trace_path=args[2];
                open=args[4];
            }
        } else if(count==2)open=args[1];
        LocalFree(args);
    }
    SetProcessDPIAware();
    WNDCLASSW wc{};
    wc.style=CS_DBLCLKS;wc.lpfnWndProc=window_proc;wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.lpszClassName=klass;
    if(!RegisterClassW(&wc))return 1;
    Editor editor(trace_path,unavailable_audio_once,cancel_capture_once);
    if(!trace_path.empty()&&!editor.trace_enabled()) {
        MessageBoxW(nullptr,L"Could not create the desktop timing log.",L"SoundTaker",MB_ICONERROR);
        return 6;
    }
    const auto window=CreateWindowExW(0,klass,L"SoundTaker beta",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1200,740,nullptr,nullptr,instance,&editor);
    if(!window)return 1;
    ShowWindow(window,show);
    UpdateWindow(window);
    if(open.empty()) SetFocus(GetDlgItem(window,open_wav));
    editor.window_ready();
    try{editor.launch_file(std::move(open));}catch(const std::exception& error){editor.show_error(error);}
    MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0) {
        if(message.message==WM_KEYDOWN) {
            try {
                if(editor.shortcut(message.wParam,message.hwnd)) continue;
            } catch(const std::exception& error) {
                editor.show_error(error);
                continue;
            }
        }
        if(message.message==WM_KEYDOWN&&message.wParam==VK_TAB&&IsDialogMessageW(window,&message))continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
