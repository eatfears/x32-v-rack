#include "ui/rack.h"
#include "scene_labels.h"
#include <algorithm>

namespace {
using namespace x32;
using namespace lcd;
using std::wstring;
enum SceneTab { cues, sceneList, snippets, paramSafe, chanSafe, midi };
constexpr int listLeft=12, footerTop=397;
constexpr int paramCounts[]={8,16,8,7};
constexpr int snippetCounts[]={27,32,32,16};
constexpr const wchar_t* safeLabels[]={L"Routing I/O",L"OutPtch/User",L"Preamp (HA)",L"Configuration",L"Channels",L"Mix Buses",L"Effects",L"Talkback"};
constexpr const wchar_t* safeCodes[]={L"Rout",L"Out",L"HA",L"Conf",L"Chan",L"Bus",L"FX",L"TB"};
constexpr const wchar_t* events[]={L"Off",L"Program Change",L"Control Change",L"Note"};

wstring slotIndex(int i) { return (i<10 ? L"0" : L"")+std::to_wstring(i); }
void heading(Canvas& c,int x,int y,int w,const wstring& text) {
    c.box(x,y,w,20,c.colors.tab);
    c.text(text,x,y,w,20,type413::compactHeading,c.colors.paper);
}
void outline(Canvas& c,int x,int y,int w,int h,DWORD color,int width=2) {
    c.box(x,y,w,width,color);
    c.box(x,y+h-width,w,width,color);
    c.box(x,y,width,h,color);
    c.box(x+w-width,y,width,h,color);
}
void checkRow(Canvas& c,int x,int y,int w,const wstring& text,bool on,bool focus) {
    c.box(x+4,y+3,14,14,c.colors.tab);
    c.box(x+6,y+5,10,10,on ? c.colors.amber : c.colors.face);
    c.text(text,x+23,y+1,w-23,19,type413::label,c.colors.paper,true);
    if (focus) outline(c,x,y,w,21,c.colors.amber);
}
wstring stripLabel(int i) {
    if (i<auxStrip) return L"Ch "+std::to_wstring(i+1);
    if (i<fxStrip) return L"Aux "+std::to_wstring(i-auxStrip+1);
    if (i<busStrip) return L"FX "+std::to_wstring((i-fxStrip)/2+1)+(i%2 ? L" R" : L" L");
    if (i<matrixStrip) return L"Bus "+std::to_wstring(i-busStrip+1);
    if (i<stereoStrip) return L"Matrix "+std::to_wstring(i-matrixStrip+1);
    if (i<dcaStrip) return i==stereoStrip ? L"L/R" : L"M/C";
    if (i<stripCount) return L"DCA "+std::to_wstring(i-dcaStrip+1);
    return L"FX "+std::to_wstring(i-stripCount+1);
}
wstring paramLabel(int col,int row) {
    constexpr const wchar_t* channel[]={L"HA Config",L"Name/Icon",L"Equalizer",L"Gate/Comp",L"Insert",L"Groups",L"Fader/Pan",L"Mute"};
    constexpr const wchar_t* bus[]={L"Mtx Sends",L"Config",L"Equalizer",L"Comp",L"Insert",L"Groups",L"Fader/Pan",L"Mute"};
    constexpr const wchar_t* system[]={L"Configuration",L"Monitor",L"Routing",L"Out Patch",L"User In",L"User Out",L"Surface state"};
    if (col==1) return L"Send Bus "+std::to_wstring(row+1);
    return col==0 ? channel[row] : col==2 ? bus[row] : system[row];
}
struct Table {
    Canvas& c;
    int x,y,height,rows,first,selected,current;
    void row(int i,std::initializer_list<int> edges,const std::vector<wstring>& values,bool left=false) const {
        int top=y+i*height/rows;
        int pitch=y+(i+1)*height/rows-top;
        int col=0,previous=x;
        for (int end:edges) {
            c.box(previous,top,end-previous,pitch,c.colors.border);
            c.box(previous+1,top+1,end-previous-2,pitch-2,
                  first+i==current ? c.colors.selectedTap : c.colors.well);
            c.text(values[col],previous+2,top,end-previous-4,pitch,type413::label,c.colors.paper,left && col>0);
            previous=end;
            ++col;
        }
        if (first+i==selected) outline(c,x,top,previous-x,pitch+1,c.colors.amber);
    }
};
Table table(Canvas& c,int y,int height,int rows,int count,int selected,int current) {
    return {c,listLeft,y,height,rows,std::clamp(selected-rows+1,0,count-rows),selected,current};
}
void safeColumn(Canvas& c,int mask,int focus) {
    heading(c,673,113,119,L"SCENE SAFES");
    for (int i=0;i<8;++i) checkRow(c,673,134+20*i,119,safeLabels[i],mask&(1<<i),focus==i);
}
}

void Rack::selectCue(int index) {
    if (!show.cue(index)) {
        int next=show.adjacentCueRow(index,1);
        index=next>=0 ? next : show.adjacentCueRow(index,-1);
    }
    cueRow=std::max(index,0);
    cueTargets={};
    cueDepth=0;
}

std::vector<int> Rack::cueIndexChoices() const {
    if (show.cues.size()>=Show::cueCount) return {};
    auto anchor=show.cue(cueRow);
    auto nextCue=show.cue(show.adjacentCueRow(cueRow,1));
    int base=anchor ? anchor->number : 0;
    int limit=nextCue ? std::min(nextCue->number,Cue::maxNumber+1) : Cue::maxNumber+1;
    std::vector<int> choices;
    for (int step:{Cue::mainIndex,Cue::subIndex,1}) {
        int next=(base/step+1)*step;
        if (next>=Cue::mainIndex && next<limit && (choices.empty() || choices.back()!=next))
            choices.push_back(next);
    }
    return choices;
}

void Rack::insertNamedCue() {
    auto choices=cueIndexChoices();
    if (std::find(choices.begin(),choices.end(),pendingCueNumber)==choices.end()) return;
    auto item=show.cue(cueRow).value_or(Cue{});
    item.number=pendingCueNumber;
    item.name=sceneName;
    item.scene=cueTargets[0].value_or(item.scene);
    item.snippet=cueTargets[1].value_or(item.snippet);
    show.detachCues();
    for (const auto& entry:show.cues)
        if (entry.second.number==item.number) return;

    int row=cueRow+int(show.cues.count(cueRow));
    int gap=row;
    while (gap<Show::cueCount && show.cues.count(gap)) ++gap;
    int shift=1;
    if (gap==Show::cueCount) {
        shift=-1;
        --row;
        gap=row;
        while (gap>=0 && show.cues.count(gap)) --gap;
        if (gap<0) return;
    }
    for (int i=gap;i!=row;i-=shift) {
        auto node=show.cues.extract(i-shift);
        node.key()=i;
        show.cues.insert(std::move(node));
    }
    auto moveReference=[&](int& ref) {
        if ((shift>0 && ref>=row && ref<gap) || (shift<0 && ref>gap && ref<=row)) ref+=shift;
    };
    moveReference(show.currentCue);
    for (auto& undo:sceneUndo) moveReference(undo->previousCue);
    show.cues.emplace(row,std::move(item));
    selectCue(row);
    ++showRevision;
}
void Rack::setCue(int row,x32::Cue item) {
    show.detachCues();
    show.cues[row]=std::move(item);
    if (row==cueRow || !show.cue(cueRow)) selectCue(row);
    ++showRevision;
}
void Rack::setSnippet(int row,x32::Snippet item) {
    show.snippets[row]=std::move(item);
    ++showRevision;
}
bool Rack::loadSnippet(int row,x32::Mixer& mix) {
    auto it=show.snippets.find(row);
    if (it==show.snippets.end() || !recallSnippet(it->second,mix,setup)) return false;
    show.currentSnippet=row;
    ++showRevision;
    syncSource(mix);
    return true;
}
bool Rack::goCue(int row,x32::Mixer& m) {
    auto cue=show.cue(row);
    if (!cue) return false;
    auto snippet=show.snippets.find(cue->snippet);
    if ((cue->scene>=0 && !show.slots[cue->scene].mix) ||
        (cue->snippet>=0 && (snippet==show.snippets.end() || !snippet->second.file))) return false;
    if (cue->scene<0 && cue->snippet<0 && !cue->midi.type) return false;
    auto nextMix=m;
    auto nextSetup=setup;
    if (cue->scene>=0) show.recall(cue->scene,nextMix,nextSetup);
    if (cue->snippet>=0 && !recallSnippet(snippet->second,nextMix,nextSetup)) return false;
    rememberSceneMix(sceneRow,m);
    m=std::move(nextMix);
    setup=std::move(nextSetup);
    if (cue->scene>=0) show.current=sceneRow=cue->scene;
    if (cue->snippet>=0) show.currentSnippet=snippetRow=cue->snippet;
    show.currentCue=row;
    outgoingMidi=cue->midi.messages();
    if (setup.preferences & (1<<6)) {
        for (int i=row+1;i<Show::cueCount;++i) {
            auto next=show.cue(i);
            if (next && !next->skip) { selectCue(i); break; }
        }
    }
    ++showRevision;
    syncSource(m);
    return true;
}

void Rack::editScenes413(int enc,int steps,bool push,x32::Mixer& m) {
    using namespace x32;
    auto moved=[&](int from,int last,int first=0){return std::clamp(from+steps,first,last);};
    if (tab==paramSafe || tab==chanSafe) {
        const bool param=tab==paramSafe;
        if (param && enc>=4) return;
        int& row=param ? paramRows[enc] : chanRows[enc];
        if (!push) row=moved(row,param ? paramCounts[enc]-1 : enc==5 ? 7 : 15);
        else setShowMask(param ? enc : 4+enc,(param ? show.parameters[enc] : show.channels[enc])^(1<<row));
        return;
    }
    if (tab==sceneList) {
        if (!push && enc<3) selectScene(moved(sceneRow,int(show.slots.size())-1));
        if (enc==0 && push && show.slots[sceneRow].mix) {
            if (setup.preferences&4) scenePrompt=ScenePrompt::go;
            else goScene(sceneRow,m);
        }
        if ((enc==3 || enc==4) && push) {
            if (presetUsb.empty()) scenePrompt=ScenePrompt::noUsb;
            else if (enc==3 && show.slots[sceneRow].mix && (setup.preferences&2)) scenePrompt=ScenePrompt::loadScene;
            else requestedFile=enc==3 ? SceneFile::loadScene : SceneFile::saveLive;
        }
        if (enc==5 && !push) safeRow=moved(safeRow,7);
        if (enc==5 && push) setSceneSafes(sceneRow,show.slots[sceneRow].safes^(1<<safeRow));
        return;
    }
    if (tab==snippets) {
        if (enc<2 && !push) snippetRow=moved(snippetRow,int(show.slots.size())-1);
        else if (enc==0 && push) {
            loadSnippet(snippetRow,m);
        } else if (enc==1 && push) {
            auto it=show.snippets.find(snippetRow);
            sceneName=it==show.snippets.end() ? "" : it->second.name;
            if (sceneName.empty()) sceneName="Snippet "+std::to_string(snippetRow);
            sceneCaret=int(sceneName.size());
            sceneLetter=1;
            editingNotes=false;
            scenePrompt=ScenePrompt::storeSnippet;
        } else if (enc>=2) {
            auto& row=snippetRows[enc-2];
            if (!push) row=moved(row,snippetCounts[enc-2]-1);
            else { show.snippets[snippetRow].scope[enc-2]^=1u<<row; ++showRevision; }
        }
        return;
    }
    auto cue=show.cue(cueRow);
    if ((enc==0 || (tab==cues && enc==1)) && !push) {
        int direction=steps>0 ? 1 : -1;
        int row=cueRow;
        for (int remaining=steps;remaining;remaining-=direction) {
            int next=show.adjacentCueRow(row,direction);
            if (next<0) break;
            row=next;
        }
        if (row!=cueRow) selectCue(row);
        return;
    }
    if (tab==midi) {
        if (!cue || push || enc<2) return;
        auto& event=cue->midi;
        if (enc==2) event.type=moved(event.type,SceneMidi::note);
        else if (!event.type) return;
        else if (enc==3) event.channel=moved(event.channel,15);
        else if (enc==4) event.number=moved(event.number,127);
        else if (event.type>=SceneMidi::controller) event.value=moved(event.value,127);
        else return;
    } else if (enc==0) { if (push) goCue(cueRow,m); return; }
    else if (enc==1) { if (!cue) return; cue->skip^=1; }
    else if (enc==2) {
        auto choices=cueIndexChoices();
        if (choices.empty()) return;
        cueDepth=std::clamp(cueDepth-steps,0,int(choices.size())-1);
        if (push) {
            pendingCueNumber=choices[cueDepth];
            sceneName.clear();
            sceneCaret=0;
            sceneLetter=1;
            editingNotes=false;
            scenePrompt=ScenePrompt::addCue;
        }
        return;
    } else if (enc==3 || enc==4) {
        auto& draft=cueTargets[enc-3];
        int ref=cue ? (enc==3 ? cue->scene : cue->snippet) : -1;
        if (!push) { draft=moved(draft.value_or(ref),int(show.slots.size())-1,-1); return; }
        if (!draft || !cue) return;
        (enc==3 ? cue->scene : cue->snippet)=*draft;
        draft.reset();
    } else {
        if (!sceneUndo.empty()) {
            if (!push) undoRow=moved(undoRow,int(sceneUndo.size())-1);
            else undoScene(undoRow,m);
        }
        return;
    }
    show.detachCues();
    show.cues[cueRow]=std::move(*cue);
    ++showRevision;
}

void Rack::drawMuteGroups413(lcd::Canvas& c,const x32::Mixer& m) const {
    c.box(0,400,800,80,c.colors.background);
    for (int i=0;i<6;++i) {
        int x=i*800/6+2,w=(i+1)*800/6-x-2;
        bool on=(m.mutedGroups&(1u<<i))!=0;
        c.box(x,405,w,75,on ? c.colors.clipLit : c.colors.well);
        outline(c,x,405,w,75,c.colors.recordLed,3);
        c.text(std::to_wstring(i+1),x+6,408,25,32,lcd::type413::activeTab,c.colors.paper);
        c.text(L"Mute Group",x+33,407,w-37,29,lcd::type413::compactHeading,c.colors.paper);
        c.text(L"MUTE",x+3,444,w-6,32,lcd::type413::heading,on ? c.colors.paper : c.colors.border);
    }
}


void Rack::drawScenes413(lcd::Canvas& c) const {
    using namespace lcd;
    using std::to_wstring;
    const auto& p=c.colors;
    c.box(0,78,800,footerTop-78,p.face);
    Encoders keys{};
    using Icon=ActionIcon;
    std::array<Icon,6> glyph{};
    auto key=[&](int i,const wchar_t* name,wstring value,const wchar_t* button,Icon symbol=Icon::none) {
        keys[i]={name,std::move(value),button};
        glyph[i]=symbol;
    };
    const auto cue=show.cue(cueRow);
    auto showTitle=[&] { c.text(L"SHOW:   "+sceneText(show.name),40,82,455,30,type413::compactHeading,p.paper,true); };
    if (tab==cues) {
        showTitle();
        const int edges[]={12,92,242,286,476,667};
        const wchar_t* titles[]={L"INDEX",L"CUE LIST",L"SKIP",L"SCENE",L"SNIPPET"};
        for (int i=0;i<5;++i) heading(c,edges[i],113,edges[i+1]-edges[i]-1,titles[i]);
        auto grid=table(c,134,225,11,Show::cueCount,cueRow,show.currentCue);
        for (int i=0;i<grid.rows;++i) {
            auto item=show.cue(grid.first+i);
            std::vector<wstring> fields(5);
            if (item) {
                fields[0]=cueIndexLabel(item->number);
                fields[1]=sceneText(item->name);
                fields[2]=item->skip ? L"×" : L"";
                if (item->scene>=0) fields[3]=slotIndex(item->scene)+L" "+sceneTitle(item->scene);
                if (item->snippet>=0) {
                    fields[4]=slotIndex(item->snippet);
                    auto it=show.snippets.find(item->snippet);
                    if (it!=show.snippets.end()) fields[4]+=L" "+sceneText(it->second.name);
                }
            }
            grid.row(i,{92,242,286,476,667},fields);
        }
        safeColumn(c,cue && cue->scene>=0 ? show.slots[cue->scene].safes : 0,-1);
        key(0,L"Select",{},L"GO");
        key(1,L"Cue Skip",{},L"SKIP",Icon::skip);
        auto choices=cueIndexChoices();
        key(2,L"Cue Index",choices.empty() ? L"" : cueIndexLabel(choices[std::min(cueDepth,int(choices.size())-1)]),L"ADD CUE",Icon::down);
        key(3,L"Scene",to_wstring(cueTargets[0].value_or(cue ? cue->scene : -1)),L"SELECT",Icon::right);
        key(4,L"Snippet",to_wstring(cueTargets[1].value_or(cue ? cue->snippet : -1)),L"SELECT",Icon::right);
        key(5,L"",{},L"UNDO",Icon::undo);
    }
    if (tab==sceneList) {
        showTitle();
        auto grid=table(c,127,235,11,int(show.slots.size()),sceneRow,show.current);
        for (int j=0;j<8;++j) c.verticalText(safeCodes[j],501+20*j,123,42,19,type413::label,p.paper);
        for (int i=0;i<grid.rows;++i) {
            int row=grid.first+i;
            const auto& slot=show.slots[row];
            std::vector<wstring> fields{slotIndex(row),sceneText(slot.name),sceneText(slot.notes)};
            for (int j=0;j<8;++j)
                fields.push_back(slot.safes&(1<<j) ? L"×" : slot.mix ? L"-" : L"");
            grid.row(i,{51,220,501,521,541,561,581,601,621,642,663},fields,true);
        }
        safeColumn(c,show.slots[sceneRow].safes,safeRow);
        key(0,L"Scene",to_wstring(sceneRow),L"LOAD");
        key(1,L"to Scene",to_wstring(sceneRow),L"SAVE",Icon::right);
        key(2,L"Name/Note",to_wstring(sceneRow),L"EDIT",Icon::right);
        key(3,L"USB Drive",{},L"LOAD SETTINGS",Icon::importFile);
        key(4,L"USB Drive",{},L"SAVE CURRENT",Icon::exportFile);
        key(5,L"Select",safeCodes[safeRow],L"SET");
    }
    if (tab==snippets) {
        heading(c,12,88,189,L"SNIPPETS");
        auto grid=table(c,108,257,12,int(show.slots.size()),snippetRow,show.currentSnippet);
        for (int i=0;i<grid.rows;++i) {
            int row=grid.first+i;
            auto it=show.snippets.find(row);
            grid.row(i,{51,201},{slotIndex(row),it==show.snippets.end() ? L"" : sceneText(it->second.name)},true);
        }
        auto it=show.snippets.find(snippetRow);
        auto filters=it==show.snippets.end() ? Snippet{}.scope : it->second.scope;
        auto list=[&](int x,int y,int width,int rows,int col,int first,auto label) {
            for (int i=0;i<rows;++i) {
                int bit=first+i;
                checkRow(c,x,y+i*277/16,width,label(bit),filters[col]&(1u<<bit),snippetRows[col]==bit);
            }
        };
        const wchar_t* params[]={L"HA Config",L"Src/Name",L"Equalizer",L"Gate/Comp",L"Insert",L"Groups",L"Fader/Pan",
            L"Mute",L"Send 1-8",L"Send 9-12",L"Send 13-16",L"Send M/C, L/R",L"Send Matrix"};
        const wchar_t* console[]={L"Monitor",L"Talkback",L"Routing",L"Out Patch",L"User In",L"User Out"};
        heading(c,213,88,98,L"PARAMETERS");
        list(213,108,98,13,0,0,[&](int r){return params[r];});
        heading(c,319,88,86,L"EFFECTS");
        list(319,108,86,8,0,13,[](int r){return L"FX "+to_wstring(r-12);});
        heading(c,319,254,86,L"CONSOLE");
        list(319,275,86,6,0,21,[&](int r){return console[r-21];});
        heading(c,411,88,124,L"CHANNELS");
        heading(c,542,88,63,L"AUX"); heading(c,609,88,62,L"BUS"); heading(c,677,88,111,L"MTX/MAIN/DCA");
        list(411,108,62,16,1,0,stripLabel); list(473,108,62,16,1,16,stripLabel);
        list(542,108,63,16,2,0,[](int r){return stripLabel(32+r);});
        list(609,108,62,16,2,16,[](int r){return stripLabel(32+r);});
        list(677,108,111,16,3,0,[](int r){return stripLabel(64+r);});
        key(0,L"Snippet",to_wstring(snippetRow),L"LOAD");
        key(1,L"Snippet",to_wstring(snippetRow),L"SAVE");
        for (int i=2;i<6;++i) key(i,L"Select",{},L"SET",Icon::select);
    }
    if (tab==paramSafe) {
        const wchar_t* titles[]={L"CHANNELS",L"BUS SENDS",L"MIX BUSES",L"CONSOLE"};
        for (int col=0;col<4;++col) {
            int x=listLeft+col*800/6;
            heading(c,x,88,111,titles[col]);
            for (int i=0;i<paramCounts[col];++i)
                checkRow(c,x,108+i*277/16,111,paramLabel(col,i),show.parameters[col]&(1<<i),paramRows[col]==i);
            key(col,L"Select",{},L"SET",Icon::select);
        }
    }
    if (tab==chanSafe) {
        const wchar_t* titles[]={L"1-16",L"17-32",L"AUX",L"BUS",L"MTX/MAIN/DCA",L"EFFECTS"};
        for (int col=0;col<6;++col) {
            int x=listLeft+col*133;
            heading(c,x,88,col==5 ? 102 : 121,titles[col]);
            int rows=col==5 ? 8 : 16;
            for (int i=0;i<rows;++i)
                checkRow(c,x,108+i*277/16,col==4 ? 106 : 82,stripLabel(16*col+i),show.channels[col]&(1<<i),chanRows[col]==i);
            key(col,L"Select",{},L"SET",Icon::select);
        }
    }
    if (tab==midi) {
        heading(c,12,89,264,L"CUE LIST");
        auto grid=table(c,109,265,13,Show::cueCount,cueRow,show.currentCue);
        for (int i=0;i<grid.rows;++i) {
            auto item=show.cue(grid.first+i);
            grid.row(i,{86,226,276},{item ? cueIndexLabel(item->number) : L"",item ? sceneText(item->name) : L"",
                     item && item->skip ? L"Skip" : L""});
        }
        heading(c,303,89,181,L"MIDI EVENT ON CUE LOAD");
        auto event=cue ? cue->midi : SceneMidi{};
        for (int i=0;i<4;++i) {
            listRowFrame413(c,303,109+20*i,181,21,event.type==i,event.type==i);
            c.text(events[i],303,109+20*i,181,20,type413::compactHeading,p.paper);
        }
        key(0,L"Scroll",to_wstring(cueRow),L"");
        key(2,L"Event Type",events[event.type],L"");
        if (event.type) {
            key(3,L"Channel",to_wstring(event.channel+1),L"");
            key(4,L"Number",to_wstring(event.number),L"");
            if (event.type>=SceneMidi::controller)
                key(5,event.type==SceneMidi::note ? L"Velocity" : L"Value",to_wstring(event.value),L"");
        }
    }
    if (sceneUtility) {
        keys={}; glyph={};
        key(0,L"Scene",to_wstring(sceneRow),L"NAME");
        key(1,L"",{},L"COPY"); key(2,L"",{},L"PASTE");
        key(3,L"Scene",to_wstring(sceneRow),L"IMPORT");
        key(4,L"Scene",to_wstring(sceneRow),L"EXPORT");
        key(5,L"Show",importShow ? L"Import" : L"Export",importShow ? L"IMPORT" : L"EXPORT");
    }
    if (scenePrompt!=ScenePrompt::none) {
        const bool cueName=scenePrompt==ScenePrompt::addCue;
        const bool sceneFields=scenePrompt==ScenePrompt::store || scenePrompt==ScenePrompt::rename;
        const bool naming=sceneFields || scenePrompt==ScenePrompt::storeSnippet || cueName;
        const bool close=scenePrompt==ScenePrompt::noUsb;
        c.box(147,92,505,270,p.paper);
        c.box(147,92,505,64,p.border);
        c.text(cueName ? L"ADD CUE" : naming ? L"NAME / NOTE" : L"WARNING",147,92,505,64,27,p.ink);
        keys={}; glyph={};
        if (naming) {
            const auto& text=editingNotes ? sceneNotes : sceneName;
            auto display=sceneText(text);
            display.insert(sceneText(text.substr(0,sceneCaret)).size(),L"│");
            const wchar_t* verb=scenePrompt==ScenePrompt::rename ? L"Edit Scene" :
                scenePrompt==ScenePrompt::storeSnippet ? L"Save Snippet" : show.slots[sceneRow].mix ? L"Overwrite Scene" : L"Save Scene";
            c.text(cueName ? L"Cue "+cueIndexLabel(pendingCueNumber) :
                   wstring(verb)+L" #"+slotIndex(scenePrompt==ScenePrompt::storeSnippet ? snippetRow : sceneRow),
                   159,163,480,38,22,p.ink);
            c.text((editingNotes ? L"Note: " : L"Name: ")+display,159,201,480,63,20,p.ink);
            if (sceneFields) key(1,L"Field",editingNotes ? L"Note" : L"Name",L"CHANGE");
            key(3,L"Cursor",to_wstring(sceneCaret),L"DELETE");
            key(4,L"Character",wstring(1,static_cast<wchar_t>(sceneCharacter())),L"INSERT");
        } else {
            const wchar_t* message=close ? L"Please insert a USB drive first" :
                scenePrompt==ScenePrompt::go ? L"Load Scene?" : scenePrompt==ScenePrompt::loadShow ? L"Load Show?" : L"Replace Scene?";
            c.text(message,155,close ? 188 : 169,489,54,23,p.ink);
            if (!close && scenePrompt!=ScenePrompt::loadShow)
                c.text(L"#"+slotIndex(sceneRow)+L": "+sceneTitle(sceneRow),155,210,489,40,22,p.ink);
        }
        auto action=[&](int x,int width,const wchar_t* label,bool confirm) {
            c.box(x,280,width,56,p.well);
            c.text(label,x,280,width,56,type413::heading,confirm ? p.amber : p.paper);
        };
        if (close) action(334,132,L"CLOSE",false);
        else { action(206,132,L"CANCEL",false); action(460,132,L"CONFIRM",true); }
        for (int i=0;i<2;++i) {
            int x=close ? 267+i*216 : 351+i*56;
            c.box(x,289,40,39,p.face);
            c.actionIcon413(x+20,308,i ? Icon::right : Icon::left);
        }
        key(0,L"Select",{},close ? L"CLOSE" : L"CANCEL",Icon::cancel);
        key(5,L"Select",{},close ? L"CLOSE" : L"CONFIRM",close ? Icon::cancel : Icon::right);
    }
    footer413(c,keys);
    for (int i=0;i<6;++i) {
        if (glyph[i]==Icon::none) continue;
        int x=i*800/6,w=(i+1)*800/6-x-2;
        c.box(x,401,w,56,p.well);
        c.actionIcon413(x+29,433,glyph[i]);
        c.text(keys[i].name,x+45,402,w-47,28,type413::compactHeading,p.paper);
        if (!keys[i].value.empty()) value413(c,x+57,431,51,keys[i].value,L"");
    }
}
