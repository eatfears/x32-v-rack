#include "scene_labels.h"
#include "ui/rack.h"
#include "mix_labels.h"
#include <algorithm>
#include <utility>

namespace {
using namespace x32;
using std::wstring;
constexpr const wchar_t* groups[] = {L"Routing I/O",L"Output Patch",L"Preamp (HA)",L"Configuration",
                                    L"Chan Process",L"Mix Buses",L"Effects",L"Talkback"};
constexpr const wchar_t* codes[] = {L"Rout",L"Out",L"HA",L"Conf",L"Chan",L"Bus",L"FX",L"TB"};
constexpr const wchar_t* events[] = {L"Off",L"Program Change",L"Control Change",L"Note"};
constexpr int paramsCount[] = {8,16,8,4};
constexpr const char letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-./_";
int moveSceneCaret(const std::string& name,int cursor,int steps) {
    while (steps && (steps<0 ? cursor>0 : cursor<int(name.size()))) {
        int direction=steps<0 ? -1 : 1;
        do cursor+=direction;
        while (cursor>0 && cursor<int(name.size()) && (static_cast<unsigned char>(name[cursor])&0xc0)==0x80);
        steps-=direction;
    }
    return cursor;
}
wstring paramName(int col,int row) {
    constexpr const wchar_t* input[] = {L"HA",L"Configuration",L"Equalizer",L"Gate / Comp",L"Insert",L"Groups",L"Fader / Pan",L"Mute / Mix Ons"};
    constexpr const wchar_t* bus[] = {L"Mix Sends",L"Configuration",L"Equalizer",L"Compressor",L"Insert",L"Groups",L"Fader / Pan",L"Mute / Matrix Ons"};
    constexpr const wchar_t* console[] = {L"Configuration",L"Solo",L"Routing",L"Output Patch"};
    if (col == 1) return L"Mix Send " + channelNumber(row);
    return col == 0 ? input[row] : col == 2 ? bus[row] : console[row];
}
wstring chanName(int col,int row) {
    return col == 5 ? L"FX " + std::to_wstring(row+1) : stripName(16*col+row);
}
}

std::wstring Rack::sceneLabel(int row) const {
    return channelNumber(row) + L": " + sceneTitle(row);
}
std::wstring Rack::sceneTitle(int row) const {
    return lcd::sceneText(show.slots[row].name);
}
void Rack::restoreShow(Show loaded,bool restoreCurrent) {
    show = std::move(loaded);
    if (!restoreCurrent) show.current=show.currentCue=show.currentSnippet=-1;
    sceneRow=std::max(0,show.current);
    selectCue(std::max(0,show.currentCue));
    snippetRow=std::max(0,show.currentSnippet);
    snippetRows={};
    sceneFocus = undoRow = 0;
    sceneUndo.clear();
    copiedScene.reset();
    scenePrompt = ScenePrompt::none;
    outgoingMidi = {};
    ++showRevision;
}
void Rack::selectScene(int row) {
    if (sceneRow!=row) scenePrompt=ScenePrompt::none;
    sceneRow=row;
    sceneFocus=0;
}
void Rack::rememberSceneMix(int row,const Mixer& m) {
    auto undo = std::make_unique<RecallUndo>();
    undo->mix = {m,setup.strips,setup.busPreset,setup.linkPreferences};
    undo->previous = show.current;
    undo->previousCue = show.currentCue;
    undo->previousSnippet = show.currentSnippet;
    undo->loaded = row;
    sceneUndo.push_back(std::move(undo));
    if (sceneUndo.size() > 100) sceneUndo.erase(sceneUndo.begin());
    undoRow = 0;
}
bool Rack::goScene(int row,Mixer& m) {
    auto& slot = show.slots[row];
    if (!slot.mix) return false;
    scenePrompt=ScenePrompt::none;
    rememberSceneMix(row,m);
    show.recall(row,m,setup);
    show.current = row;
    outgoingMidi = profile==lcd::Profile::classic && !show.independentCues ? slot.midi.messages() : std::array<unsigned,2>{};
    int next = show.next(row);
    sceneRow = ((setup.preferences & (1<<6)) && next >= 0) ? next : row;
    sceneFocus = 0;
    ++showRevision;
    syncSource(m);
    return true;
}
bool Rack::undoScene(int stepsBack,Mixer& m) {
    if (stepsBack<0 || stepsBack>=int(sceneUndo.size())) return false;
    auto at=sceneUndo.end()-1-stepsBack;
    auto& undo=**at;
    Show previous;
    previous.slots[0].mix=std::make_shared<SceneMix>(undo.mix);
    previous.recall(0,m,setup);
    show.current=undo.previous;
    show.currentCue=undo.previousCue;
    show.currentSnippet=undo.previousSnippet;
    selectScene(undo.loaded);
    sceneUndo.erase(at,sceneUndo.end());
    undoRow=0;
    ++showRevision;
    syncSource(m);
    return true;
}
void Rack::storeScene(int row,std::string name,std::string notes,const Mixer& m) {
    if (profile==lcd::Profile::v4_13) show.detachCues();
    auto& slot=show.slots[row];
    slot.mix=std::make_shared<SceneMix>(SceneMix{m,setup.strips,setup.busPreset,setup.linkPreferences});
    slot.name=std::move(name);
    slot.notes=std::move(notes);
    ++showRevision;
}
bool Rack::renameScene(int row,std::string name,std::string notes) {
    auto& slot=show.slots[row];
    if (!slot.mix) return false;
    if (slot.name!=name || slot.notes!=notes) {
        slot.name=std::move(name);
        slot.notes=std::move(notes);
        ++showRevision;
    }
    return true;
}
bool Rack::copyScene(int from,int to) {
    if (!show.slots[from].mix) return false;
    show.slots[to]=show.slots[from];
    ++showRevision;
    return true;
}
bool Rack::deleteScene(int row) {
    if (!show.slots[row].mix) return false;
    show.slots[row]={};
    if (show.current==row) show.current=-1;
    if (!show.independentCues && show.currentCue==row) show.currentCue=-1;
    for (auto& undo:sceneUndo) {
        if (undo->previous==row) undo->previous=-1;
        if (!show.independentCues && undo->previousCue==row) undo->previousCue=-1;
    }
    ++showRevision;
    return true;
}
bool Rack::setShowMask(int field,int value) {
    if (field<0 || field>=10 || value<0) return false;
    int maximum=field<4 ? Show::parameterLimits[field] : field==9 ? 255 : 65535;
    if (value>maximum) return false;
    int& mask=field<4 ? show.parameters[field] : show.channels[field-4];
    if (mask!=value) { mask=value; ++showRevision; }
    return true;
}
void Rack::setShowName(std::string name) {
    if (show.name!=name) { show.name=std::move(name); ++showRevision; }
}
void Rack::setSceneSafes(int row,int mask) {
    if (show.slots[row].safes!=mask) { show.slots[row].safes=mask; ++showRevision; }
}
void Rack::receiveSceneMidi(unsigned message,Mixer& m) {
    int row = (message >> 8) & 127;
    if (!ready() || shutdownScreen || consoleLocked || show.midiSafe || !(setup.midiOptions & 16) ||
        !(setup.midiOptions & 1) || (message & 255) != 0xc0 || row >= 100 ||
        !show.slots[row].mix || scenePrompt != ScenePrompt::none) return;
    if (setup.preferences & 4) {
        page = rackart::scenesKey;
        layer = 0;
        tab = profile==lcd::Profile::v4_13 ? 1 : 0;
        sceneUtility = muteGroupsOpen = false;
        notice.clear();
        sceneRow = row;
        scenePrompt = ScenePrompt::go;
    } else goScene(row,m);
}
std::array<unsigned,2> Rack::takeSceneMidi() { return std::exchange(outgoingMidi,{}); }
Rack::SceneFile Rack::takeSceneFile() { return std::exchange(requestedFile,SceneFile::none); }
std::wstring Rack::sceneFileName(SceneFile action) const {
    if (action != SceneFile::saveScene && action != SceneFile::saveLive) return {};
    int row = action == SceneFile::saveScene ? sceneRow : show.current;
    auto name = row >= 0 ? sceneTitle(row) : wstring{};
    for (auto& ch : name)
        if (ch < 32 || wstring(L"<>:\"/\\|?*").find(ch) != wstring::npos) ch = L'_';
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    if (name.empty()) name = row >= 0 ? L"Scene " + channelNumber(row) : L"Live Mix";
    auto stem = name.substr(0,name.find(L'.'));
    for (auto& ch : stem) if (ch >= L'a' && ch <= L'z') ch -= L'a'-L'A';
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        (stem.size() == 4 && (stem.substr(0,3) == L"COM" || stem.substr(0,3) == L"LPT") &&
         stem[3] >= L'1' && stem[3] <= L'9')) name.insert(0,L"_");
    return name + L".scn";
}
void Rack::sceneFile(SceneFile action,const std::filesystem::path& path,const Mixer& m) {
    if (path.empty()) return;
    auto& slot = show.slots[sceneRow];
    switch (action) {
    case SceneFile::saveLive: {
        // The store target may already point at the next empty slot.
        auto current = show.current>=0 ? show.slots[show.current] : Scene{};
        current.mix = std::make_shared<SceneMix>(SceneMix{m,setup.strips,setup.busPreset,setup.linkPreferences});
        writeScn(path,current);
        break;
    }
    case SceneFile::saveScene: if (slot.mix) writeScn(path,slot); break;
    case SceneFile::saveShow: exportShw(path,show); break;
    case SceneFile::loadScene: {
        auto scene=readScn(path);
        // Skip and MIDI belong to the cue in the show index, outside the .scn file.
        scene.skip=slot.skip;
        scene.midi=slot.midi;
        slot=std::move(scene);
        ++showRevision;
        break;
    }
    case SceneFile::loadShow: restoreShow(importShw(path),false); break;
    default: return;
    }
    usbAccessUntil = GetTickCount64()+450;
}
char Rack::sceneCharacter() const { return letters[sceneLetter]; }

void Rack::confirmScene(bool yes,Mixer& m) {
    auto prompt = std::exchange(scenePrompt,ScenePrompt::none);
    if (!yes) return;
    switch (prompt) {
    case ScenePrompt::go: goScene(sceneRow,m); break;
    case ScenePrompt::store: {
        storeScene(sceneRow,sceneName,sceneNotes,m);
        sceneFocus=0;
        break;
    }
    case ScenePrompt::rename: renameScene(sceneRow,sceneName,sceneNotes); break;
    case ScenePrompt::addCue: insertNamedCue(); break;
    case ScenePrompt::storeSnippet: {
        auto& sn=show.snippets[snippetRow];
        sn.name=sceneName;
        captureSnippet(sn,m,setup);
        ++showRevision;
        break;
    }
    case ScenePrompt::paste: show.slots[sceneRow] = *copiedScene; ++showRevision; break;
    case ScenePrompt::loadScene: requestedFile = SceneFile::loadScene; break;
    case ScenePrompt::loadShow: requestedFile = SceneFile::loadShow; break;
    default: break;
    }
}

void Rack::editScenes(int enc,int steps,bool push,Mixer& m) {
    auto turn = [&](int& v,int last) { v = std::clamp(v+steps,0,last); };
    auto& slot = show.slots[sceneRow];
    if (scenePrompt != ScenePrompt::none) {
        const bool preview=profile==lcd::Profile::v4_13;
        if (preview && push && (enc==0 || enc==5)) { confirmScene(enc==5,m); return; }
        const bool sceneFields=scenePrompt==ScenePrompt::rename || scenePrompt==ScenePrompt::store;
        if (sceneFields || scenePrompt==ScenePrompt::storeSnippet || scenePrompt==ScenePrompt::addCue) {
            if (preview && enc==1 && push && sceneFields) {
                editingNotes=!editingNotes;
                sceneCaret=int((editingNotes ? sceneNotes : sceneName).size());
            }
            auto& draft=editingNotes ? sceneNotes : sceneName;
            if (enc == 3 && !push) sceneCaret=moveSceneCaret(draft,sceneCaret,steps);
            if (enc == 3 && push && sceneCaret) {
                int previous=moveSceneCaret(draft,sceneCaret,-1);
                draft.erase(previous,sceneCaret-previous);
                sceneCaret=previous;
            }
            if (enc == 4 && !push) turn(sceneLetter,int(sizeof(letters))-2);
            if (enc == 4 && push && draft.size()<(editingNotes ? 256u : 32u)) draft.insert(sceneCaret++,1,letters[sceneLetter]);
            if (enc == 5 && push) confirmScene(true,m);
        }
        return;
    }
    auto nameEditor = [&](ScenePrompt prompt,int row) {
        scenePrompt = prompt;
        sceneName = show.slots[row].name;
        sceneNotes = show.slots[row].notes;
        editingNotes=false;
        if (sceneName.empty() && prompt == ScenePrompt::store)
            sceneName = "Scene " + std::to_string(profile==lcd::Profile::v4_13 ? row : row+1);
        sceneCaret = int(sceneName.size());
        sceneLetter = 1;
    };
    bool overwrite = (setup.preferences & 2) != 0;
    if (profile==lcd::Profile::v4_13 && !sceneUtility) {
        if (tab==1 && push && (enc==1 || enc==2)) {
            if (enc==1 || slot.mix) nameEditor(enc==1 ? ScenePrompt::store : ScenePrompt::rename,sceneRow);
        } else editScenes413(enc,steps,push,m);
        return;
    }
    if (sceneUtility) {
        if (profile==lcd::Profile::v4_13 && push && enc>=3 && presetUsb.empty()) {
            scenePrompt=ScenePrompt::noUsb;
            return;
        }
        if (!push) {
            if (enc == 0 || enc == 3 || enc == 4) turn(sceneRow,99);
            if (enc == 5) importShow = steps < 0;
        } else switch (enc) {
        case 0: if (slot.mix) nameEditor(ScenePrompt::rename,sceneRow); break;
        case 1: if (slot.mix) copiedScene = slot; break;
        case 2:
            if (copiedScene) {
                scenePrompt = ScenePrompt::paste;
                if (!slot.mix || !overwrite) confirmScene(true,m);
            }
            break;
        case 3: if (slot.mix && overwrite) scenePrompt = ScenePrompt::loadScene;
                else requestedFile = SceneFile::loadScene;
                break;
        case 4: if (slot.mix) requestedFile = SceneFile::saveScene; break;
        case 5:
            if (importShow) scenePrompt = ScenePrompt::loadShow;
            else requestedFile = SceneFile::saveShow;
            break;
        }
        return;
    }
    if (tab == 0) {
        switch (enc) {
        case 0:
            sceneFocus = 0;
            if (!push) {
                int direction=steps>0 ? 1 : -1;
                int cursor=sceneRow;
                while (steps && cursor+direction>=0 && cursor+direction<100) {
                    cursor+=direction;
                    if (!show.slots[cursor].skip) {
                        sceneRow=cursor;
                        steps-=direction;
                    }
                }
            }
            else if (slot.mix) {
                if (setup.preferences & 4) scenePrompt = ScenePrompt::go;
                else goScene(sceneRow,m);
            }
            break;
        case 1:
            sceneFocus = 1;
            if (!push) turn(sceneRow,99);
            else { show.slots[sceneRow].skip ^= 1; ++showRevision; }
            break;
        case 2:
            sceneFocus = 2;
            if (!sceneUndo.empty()) {
                if (!push) turn(undoRow,int(sceneUndo.size())-1);
                else undoScene(undoRow,m);
            }
            break;
        case 3:
            sceneFocus = 3;
            if (!push) turn(sceneRow,99);
            else {
                nameEditor(ScenePrompt::store,sceneRow);
                if (show.slots[sceneRow].mix && !overwrite) confirmScene(true,m);
            }
            break;
        case 4: if (push) requestedFile = SceneFile::saveLive; break;
        case 5:
            sceneFocus = 0;
            if (!push) turn(safeRow,7);
            else setSceneSafes(sceneRow,slot.safes ^ (1<<safeRow));
            break;
        }
    } else if (tab == 1) {
        auto& midi = slot.midi;
        if (enc == 0 && !push) turn(sceneRow,99);
        else if (enc == 1 && push) show.midiSafe ^= 1;
        else if (enc == 2 && !push) turn(midi.type,3);
        else if (enc == 3 && !push && midi.type) turn(midi.channel,15);
        else if (enc == 4 && !push && midi.type) turn(midi.number,127);
        else if (enc == 5 && !push && midi.type >= SceneMidi::controller) turn(midi.value,127);
        else return;
        if (enc != 0) ++showRevision;
    } else if (tab == 2 && enc < 4) {
        paramRows[enc]=std::min(paramRows[enc],paramsCount[enc]-1);
        if (!push) turn(paramRows[enc],paramsCount[enc]-1);
        else setShowMask(enc,show.parameters[enc] ^ (1<<paramRows[enc]));
    } else if (tab == 3) {
        if (!push) turn(chanRows[enc],enc==5 ? 7 : 15);
        else setShowMask(4+enc,show.channels[enc] ^ (1<<chanRows[enc]));
    }
}

void Rack::drawScenes(lcd::Canvas& c) const {
    using namespace lcd;
    drawTabs(c);
    c.pageBody();
    std::array<Encoder,6> knobs{};
    const auto& slot = show.slots[sceneRow];
    if (tab <= 1 || sceneUtility) {
        const RecallUndo* undo = sceneUndo.empty() ? nullptr : sceneUndo[sceneUndo.size()-1-undoRow].get();
        int focus = tab==0 && !sceneUtility && sceneFocus==2 && undo ? undo->previous : sceneRow;
        // A live mix before the first recall has no scene row to highlight.
        int scrollRow = focus >= 0 ? focus : sceneRow;
        c.text(L"Show:",22,91,70,25,16,c.colors.textInk,true);
        c.box(97,97,153,19,c.colors.border);
        c.box(98,98,151,17,c.colors.paper);
        c.text(lcd::sceneText(show.name),98,96,151,21,15);
        constexpr int x0 = 14, top = 125, rowHeight = 18, right = 659;
        int start = std::clamp(scrollRow-6,0,87);
        for (int r=0;r<13;++r) {
            int row = start+r, y = top+r*rowHeight;
            const auto& s = show.slots[row];
            c.box(x0,y,right-x0,rowHeight,row==focus ? c.colors.sceneFocus : c.colors.paper);
            c.line(x0,y,right,y,c.colors.border);
            c.text(channelNumber(row),x0+2,y,38,rowHeight,14,c.colors.textInk,row==show.current);
            c.text(lcd::sceneText(s.name),56,y,192,rowHeight,14,c.colors.textInk,row==show.current,true);
            if (s.skip) c.text(L"Skip",249,y,43,rowHeight,13);
            if (row==show.current) c.text(L"►",295,y,25,rowHeight,14);
            for (int i=0;i<9;++i) {
                bool set = i==8 ? s.midi.type!=0 : (s.safes & (1<<i))!=0;
                if (set) c.text(L"×",494+18*i,y,18,rowHeight,16);
            }
        }
        for (int x : {x0,53,249,293,494,right}) c.line(x,top,x,top+13*rowHeight,c.colors.border);
        for (int i=0;i<9;++i) {
            int x = 494+18*i;
            c.verticalText(i<8 ? codes[i] : L"MIDI",x,top,40,18);
            c.line(x,top,x,top+13*rowHeight,c.colors.border);
        }
        c.line(x0,top+13*rowHeight,right,top+13*rowHeight,c.colors.border);
        if (sceneUtility) {
            c.text(L"UTILITY",664,122,128,26,17,c.colors.textInk,true);
            knobs[0] = {L"Scene",channelNumber(sceneRow),L"Name"};
            knobs[1].button = L"Copy";
            knobs[2].button = L"Paste";
            knobs[3] = {L"Scene",channelNumber(sceneRow),L"Import",sceneRow/99.f};
            knobs[4] = {L"Scene",channelNumber(sceneRow),L"Export",sceneRow/99.f};
            knobs[5] = {L"Show",importShow ? L"Import" : L"Export",importShow ? L"Import" : L"Export",float(!importShow)};
        } else if (tab == 0) {
            c.text(L"Scene Safes",672,115,121,22,16,c.colors.textInk,true,true);
            for (int i=0;i<8;++i) {
                int y = 139+17*i;
                if (i==safeRow) {
                    c.line(671,y,792,y,c.colors.sceneCursor,2);
                    c.line(671,y+17,792,y+17,c.colors.sceneCursor,2);
                    c.line(671,y,671,y+17,c.colors.sceneCursor,2);
                    c.line(792,y,792,y+17,c.colors.sceneCursor,2);
                }
                c.check(675,y+1,groups[i],slot.safes & (1<<i),117);
            }
            knobs[0] = {L"Scene",channelNumber(sceneRow),L"Go",sceneRow/99.f};
            knobs[1] = {L"Scene Skip",channelNumber(sceneRow),L"Skip",sceneRow/99.f,bool(show.slots[sceneRow].skip)};
            knobs[2] = {L"Undo to",undo ? (undo->previous >= 0 ? channelNumber(undo->previous) : L"Live Mix") : L"—",
                        L"Undo",sceneUndo.size()>1 ? float(undoRow)/(sceneUndo.size()-1) : 0.f};
            knobs[3] = {L"to Scene",channelNumber(sceneRow),L"Save Settings",sceneRow/99.f};
            knobs[4] = {L"USB Drive",L"Live Mix",L"Save Settings",-1};
            knobs[5] = {L"Select",codes[safeRow],L"Set",safeRow/7.f,bool(slot.safes & (1<<safeRow))};
        } else {
            c.text(L"MIDI Event",663,120,132,27,17,c.colors.textInk,true);
            c.text(events[slot.midi.type],664,156,129,46,16);
            c.check(669,235,L"MIDI Safe",show.midiSafe,120);
            knobs[0] = {L"Scene",channelNumber(sceneRow),{},sceneRow/99.f};
            knobs[1] = {L"MIDI In",{},L"Safe",-1,bool(show.midiSafe)};
            knobs[2] = {L"MIDI Event",events[slot.midi.type],{},slot.midi.type/3.f};
            if (slot.midi.type) {
                knobs[3] = {L"Channel",std::to_wstring(slot.midi.channel+1),{},slot.midi.channel/15.f};
                knobs[4] = {L"Number",std::to_wstring(slot.midi.number),{},slot.midi.number/127.f};
            }
            if (slot.midi.type >= SceneMidi::controller)
                knobs[5] = {slot.midi.type==SceneMidi::note ? L"Velocity" : L"Value",std::to_wstring(slot.midi.value),{},slot.midi.value/127.f};
        }
    } else {
        bool param = tab == 2;
        constexpr const wchar_t* paramTitles[] = {L"Input Channels",L"Mix Sends",L"Mix Buses",L"Console"};
        constexpr const wchar_t* chanTitles[] = {L"Channels 1–16",L"Channels 17–32",L"Aux / FX",L"Mix Buses",L"Main / Matrix",L"Effects Slots"};
        int cols = param ? 4 : 6;
        for (int col=0;col<cols;++col) {
            int x = 5+col*790/cols, w = 790/cols-4;
            int rows = param ? paramsCount[col] : col==5 ? 8 : 16;
            int cursor = std::min(param ? paramRows[col] : chanRows[col],rows-1);
            int mask = param ? show.parameters[col] : show.channels[col];
            c.text(param ? paramTitles[col] : chanTitles[col],x,87,w,28,15,c.colors.textInk,true);
            for (int row=0;row<rows;++row) {
                int y = 116+row*16;
                if (row==cursor) c.box(x,y,w,17,c.colors.amber);
                auto label = param ? paramName(col,row) : chanName(col,row);
                c.check(x+3,y,label.c_str(),mask & (1<<row),w-4);
            }
            knobs[col] = {L"Select",param ? paramName(col,cursor) : chanName(col,cursor),L"Set",float(cursor)/(rows-1),bool(mask & (1<<cursor))};
        }
    }
    if (scenePrompt != ScenePrompt::none) {
        bool naming = scenePrompt == ScenePrompt::store || scenePrompt == ScenePrompt::rename;
        c.panel(130,154,540,153,c.colors.well);
        wstring title;
        switch (scenePrompt) {
        case ScenePrompt::go: title = L"Load Scene " + sceneLabel(sceneRow); break;
        case ScenePrompt::store: title = (show.slots[sceneRow].mix ? L"Overwrite Scene " : L"Save Scene ") + channelNumber(sceneRow); break;
        case ScenePrompt::rename: title = L"Name Scene " + channelNumber(sceneRow); break;
        case ScenePrompt::loadShow: title = L"Import Show and replace all scenes?"; break;
        default: title = L"Replace Scene " + channelNumber(sceneRow) + L"?"; break;
        }
        c.text(title,142,163,516,34,21,c.colors.paper,true);
        knobs = {};
        if (naming) {
            auto draft = lcd::sceneText(sceneName);
            draft.insert(lcd::sceneText(sceneName.substr(0,sceneCaret)).size(),L"│");
            c.box(162,207,476,34,c.colors.paper);
            c.text(draft,165,207,470,34,19);
            knobs[3] = {L"Cursor",std::to_wstring(sceneCaret),L"Delete"};
            knobs[4] = {L"Character",wstring(1,letters[sceneLetter]),L"Insert"};
            knobs[5].button = L"Save";
        }
        c.text(L"PAGE LEFT: Cancel             PAGE RIGHT: Confirm",140,257,520,36,17,c.colors.paper);
    }
    for (int i=0;i<6;++i) c.encoder(i,knobs[i]);
}
