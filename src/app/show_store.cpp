#include "show_store.h"
#include <iomanip>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include "platform/native.h"

namespace x32 {
namespace fs = std::filesystem;
namespace {
constexpr auto manifest = L"Show.shw";
constexpr auto stateFile = L"Rack.state";

void invalidState() { throw std::runtime_error("Invalid show folder state."); }

// Another instance may read or save the bank between autosaves.
class FolderLock {
    HANDLE file;
  public:
    explicit FolderLock(const fs::path& folder) {
        file=CreateFileW((folder/L".lock").c_str(),GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_HIDDEN,nullptr);
        if (file==INVALID_HANDLE_VALUE) throw std::runtime_error("Show folder unavailable.");
        OVERLAPPED range{};
        if (!LockFileEx(file,LOCKFILE_EXCLUSIVE_LOCK,0,1,0,&range)) {
            CloseHandle(file);
            throw std::runtime_error("Could not lock show folder.");
        }
    }
    ~FolderLock() { CloseHandle(file); }
};

unsigned long long readGeneration(std::istream& in) {
    std::string header;
    unsigned long long value;
    std::getline(in,header);
    if (header!="X32Rack State 1" || !(in>>value) || !value) invalidState();
    return value;
}

unsigned long long readState(const fs::path& path,Show& show,std::array<std::string,100>& remainders) {
    std::istringstream in(readSceneFile(path));
    auto generation=readGeneration(in);
    std::string key;
    if (!(in>>show.current>>show.midiSafe) ||
        show.current < -1 || show.current >= 100 || (show.current>=0 && !show.slots[show.current].mix) ||
        show.midiSafe<0 || show.midiSafe>1) invalidState();
    while (in>>key) {
        if (key=="end") {
            in>>std::ws;
            if (!in.eof()) invalidState();
            return generation;
        }
        if (key=="lastSnippet") {
            if (!(in>>show.currentSnippet) || show.currentSnippet<0 || show.currentSnippet>=100) invalidState();
            auto it=show.snippets.find(show.currentSnippet);
            if (it==show.snippets.end() || !it->second.file) invalidState();
            continue;
        }
        if (key=="cueState") {
            int independent;
            if (!(in>>independent>>show.currentCue) || independent<0 || independent>1 ||
                show.currentCue < -1 || show.currentCue>=Show::cueCount) invalidState();
            if (independent) show.detachCues();
            if (show.currentCue>=0 && !show.cue(show.currentCue)) invalidState();
            continue;
        }
        if (key=="name") {
            if (!(in>>std::quoted(show.name)) || show.name.size()>64) invalidState();
            continue;
        }
        int i;
        if (!(in>>i) || i<0 || i>=100) invalidState();
        auto& slot=show.slots[i];
        if (key=="mix" && slot.mix) {
            if (!(in>>std::quoted(remainders[i]))) invalidState();
            restoreMixRemainder(slot,remainders[i]);
        } else if (key=="notes" && slot.mix) {
            if (!(in>>std::quoted(slot.notes))) invalidState();
        } else if (key=="empty" && !slot.mix) {
            auto& m=slot.midi;
            if (!(in>>std::quoted(slot.name)>>std::quoted(slot.notes)>>slot.skip>>slot.safes
                    >>m.type>>m.channel>>m.number>>m.value) || slot.name.size()>32 ||
                slot.skip<0 || slot.skip>1 || slot.safes<0 || slot.safes>255 ||
                m.type<0 || m.type>3 || m.channel<0 || m.channel>15 || m.number<0 ||
                m.number>127 || m.value<0 || m.value>127) invalidState();
        } else invalidState();
    }
    throw std::runtime_error("Incomplete show folder state.");
}
bool multiline(const std::string& value) { return value.find_first_of("\r\n")!=std::string::npos; }
}

Show ShowStore::openExisting() {
    if (!fs::is_regular_file(folder/manifest) || !fs::is_regular_file(folder/stateFile)) invalidState();
    return open();
}

Show ShowStore::open() {
    fs::create_directories(folder);
    FolderLock lock(folder);
    finishCommit();
    auto index=folder/manifest;
    if (fs::exists(index)) {
        auto show=importShw(index,true);
        generation=readState(folder/stateFile,show,remainders);
        previous=show;
        return show;
    }
    // Never replace a missing index with an empty bank.
    if (fs::exists(folder/stateFile)) invalidState();
    for (int i=0;i<100;++i)
        if (fs::exists(showScenePath(index,i)) || fs::exists(showSnippetPath(index,i))) invalidState();
    Show show;
    saveLocked(show);
    return show;
}

// A completed .commit directory holds one transaction. After an interruption,
// installed files are already gone from the journal. Install the rest on startup.
void ShowStore::finishCommit() {
    auto journal=folder/L".commit";
    if (!fs::exists(journal)) return;
    auto install=[&](const fs::path& name) {
        auto staged=journal/name;
        if (fs::exists(staged) && !MoveFileExW(staged.c_str(),(folder/name).c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not finish saving the show folder.");
    };
    auto applyFile=[&](const fs::path& name) {
        auto removed=journal/(name.wstring()+L".delete");
        if (fs::exists(removed)) {
            auto target=folder/name;
            if (fs::exists(target) && !fs::is_regular_file(target)) invalidState();
            fs::remove(target);
            fs::remove(removed);
        } else install(name);
    };
    for (int i=0;i<100;++i) {
        applyFile(showScenePath(manifest,i));
        applyFile(showSnippetPath(manifest,i));
    }
    install(stateFile);
    install(manifest);
    fs::remove(journal);
}

void ShowStore::save(const Show& show) {
    FolderLock lock(folder);
    finishCommit();
    std::ifstream current(folder/stateFile);
    if ((current ? readGeneration(current) : 0)!=generation)
        throw std::runtime_error("Another instance modified the show.");
    current.close();
    saveLocked(show);
}

void ShowStore::saveLocked(const Show& show) {
    auto stage=folder/L".writing";
    // Only temporary files from an uncommitted write belong here.
    if (fs::exists(stage)) fs::remove_all(stage);
    fs::create_directory(stage);
    auto nextRemainders=remainders;
    auto diskShow=show;
    std::ostringstream state;
    state<<"X32Rack State 1\n"<<generation+1<<' '<<show.current<<' '<<show.midiSafe<<'\n';
    state<<"cueState "<<int(show.independentCues)<<' '<<show.currentCue<<'\n';
    if (show.currentSnippet>=0) state<<"lastSnippet "<<show.currentSnippet<<'\n';
    for (int i=0;i<int(show.slots.size());++i) {
        auto file=showSnippetPath(stage/manifest,i);
        auto it=show.snippets.find(i);
        const auto data=it==show.snippets.end() ? nullptr : it->second.file;
        if (previous) {
            auto old=previous->snippets.find(i);
            const auto prior=old==previous->snippets.end() ? nullptr : old->second.file;
            if (prior==data) continue;
            if (!data && prior) writeSceneFile(file.wstring()+L".delete",{});
        }
        if (data) writeSceneFile(file,*data);
    }
    if (multiline(show.name)) {
        state<<"name "<<std::quoted(show.name)<<'\n';
        diskShow.name.clear();
    }
    for (int i=0;i<100;++i) {
        const auto& s=show.slots[i];
        auto file=showScenePath(stage/manifest,i);
        const auto* old=previous ? &previous->slots[i] : nullptr;
        if (!s.mix) {
            nextRemainders[i].clear();
            if (old && old->mix) writeSceneFile(file.wstring()+L".delete",{});
            const auto& m=s.midi;
            if (!s.name.empty() || !s.notes.empty() || s.skip || s.safes || m.type || m.channel || m.number || m.value)
                state<<"empty "<<i<<' '<<std::quoted(s.name)<<' '<<std::quoted(s.notes)<<' '<<s.skip<<' '
                     <<s.safes<<' '<<m.type<<' '<<m.channel<<' '<<m.number<<' '<<m.value<<'\n';
            continue;
        }
        auto& disk=diskShow.slots[i];
        if (multiline(s.notes) || s.notes.size()>4096) {
            state<<"notes "<<i<<' '<<std::quoted(s.notes)<<'\n';
            disk.notes.clear();
        }
        if (!old || old->mix!=s.mix || old->name!=s.name || old->notes!=s.notes || old->safes!=s.safes) {
            auto bytes=storedScn(disk);
            auto native=importScn(bytes);
            nextRemainders[i]=mixRemainder(*s.mix,*native.mix);
            writeSceneFile(file,bytes);
        }
        if (!nextRemainders[i].empty()) state<<"mix "<<i<<' '<<std::quoted(nextRemainders[i])<<'\n';
    }
    state<<"end\n";
    writeSceneFile(stage/stateFile,state.str());
    writeSceneFile(stage/manifest,"#4.0#\n"+showIndex(diskShow));
    fs::rename(stage,folder/L".commit");
    finishCommit();
    ++generation;
    previous=show;
    remainders=std::move(nextRemainders);
}
}
