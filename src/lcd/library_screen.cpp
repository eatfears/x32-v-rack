#include "ui/rack.h"
#include "effects/effects.h"
#include "lcd/mix_labels.h"
#include <algorithm>
#include <cwctype>
#include <utility>

namespace {
using namespace x32;
namespace fs=std::filesystem;
using std::wstring;
constexpr const wchar_t* scopes[][6]={
    {L"Head Amp",L"Configuration",L"Gate",L"Compressor",L"Equalizer",L"Sends"},
    {L"Channel Inputs",L"Analog Out",L"Auxiliary Out",L"P16 Out",L"Card Out",L"AES50 Out"}
};
constexpr const wchar_t* extensions[]={L".chn",L".efx",L".rou"};
constexpr const char* alphabets[]={"ABCDEFGHIJKLMNOPQRSTUVWXYZ ","abcdefghijklmnopqrstuvwxyz ","0123456789-_. "};
wstring wideText(const std::string& value) {
    if (value.empty()) return {};
    int n=MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),nullptr,0);
    wstring out(n,0);
    MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),out.data(),n);
    return out;
}
wstring number(int row) { return (row<9 ? L"0" : L"")+std::to_wstring(row+1); }
int moveCaret(const std::string& value,int cursor,int steps) {
    // Position is a character boundary in the imported preset's UTF-8 name.
    while (steps && (steps<0 ? cursor>0 : cursor<int(value.size()))) {
        int direction=steps<0 ? -1 : 1;
        do cursor+=direction;
        while (cursor>0 && cursor<int(value.size()) && (static_cast<unsigned char>(value[cursor])&0xc0)==0x80);
        steps-=direction;
    }
    return cursor;
}
fs::path filename(const std::string& name,int bank) {
    auto stem=wideText(name);
    if (stem.empty() || stem.back()==L'.' || stem.back()==L' ' ||
        stem.find_first_of(L"<>:\"/\\|?*")!=wstring::npos ||
        std::any_of(stem.begin(),stem.end(),[](wchar_t c){return c<32;}))
        throw std::runtime_error("Invalid file name.");
    auto first=stem.substr(0,stem.find(L'.'));
    std::transform(first.begin(),first.end(),first.begin(),::towupper);
    if (first==L"CON" || first==L"AUX" || first==L"PRN" || first==L"NUL" ||
        (first.size()==4 && (first.substr(0,3)==L"COM" || first.substr(0,3)==L"LPT") && iswdigit(first[3])))
        throw std::runtime_error("Windows reserves this file name.");
    return stem+extensions[bank];
}
}

int Rack::channelScope() const {
    return channelUtility && tab >= 2 && tab <= 4 ? 1 << tab : libraryTabs[0].scope;
}
int Rack::focusedPreset() const {
    const int bankIndex = libraryBank();
    const auto& t=libraryTabs[bankIndex];
    return t.focus==2 ? t.store : t.load;
}
void Rack::listPresetUsb() {
    const int bankIndex = libraryBank();
    if (presetUsb.empty()) throw std::runtime_error("USB drive unavailable.");
    std::vector<UsbItem> items;
    for (const auto& entry:fs::directory_iterator(presetUsb/usbDirectory)) {
        auto attr=GetFileAttributesW(entry.path().c_str());
        if (attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        auto ext=entry.path().extension().wstring();
        std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);
        bool dir=entry.is_directory();
        if (dir || (!usbFoldersOpen && entry.is_regular_file() && (ext==extensions[bankIndex] || (bankIndex==1 && ext==L".fx"))))
            items.push_back({entry.path().filename(),dir});
    }
    std::sort(items.begin(),items.end(),[](const auto& a,const auto& b) {
        return a.folder!=b.folder ? a.folder>b.folder : a.name<b.name;
    });
    if (!usbDirectory.empty()) items.insert(items.begin(),{L"..",true});
    usbItems=std::move(items);
    usbRow=0;
}
void Rack::confirmLibrary(bool yes,x32::Mixer& m) {
    if (libraryDialog==LibraryDialog::dpName) {
        if (yes) setup.dp48.names[dpGroup]=presetName;
        libraryDialog=LibraryDialog::none;
        return;
    }
    const int bankIndex = libraryBank();
    auto dialog=std::exchange(libraryDialog,LibraryDialog::none);
    if (!yes || dialog==LibraryDialog::error) { pendingImport.reset(); return; }
    auto& t=libraryTabs[bankIndex];
    auto& slots=presets[bankIndex];
    auto bank=PresetBank(bankIndex);
    int target=bankIndex==1 ? fxSlot : displayStrip;
    try {
        switch (dialog) {
        case LibraryDialog::load:
            if (slots[t.load]) recallPreset(*slots[t.load],bank,target,channelUtility ? channelScope() : bankIndex==2 && profile==lcd::Profile::v4_13 ? routingRecall413 : t.scope,m,setup,
                profile==lcd::Profile::v4_13 ? PresetScopeLayout::v413 : PresetScopeLayout::classic);
            syncSource(m);
            return;
        case LibraryDialog::name:
            if (slots[t.store] && (setup.preferences&2)) {
                libraryDialog=LibraryDialog::overwrite;
                return;
            }
            [[fallthrough]];
        case LibraryDialog::overwrite: {
            auto p=capturePreset(bank,target,m,setup,channelUtility && tab>=2 && tab<=4 ? 1<<tab : 63);
            p.name=presetName;
            slots[t.store]=std::make_shared<Preset>(std::move(p));
            t.load=t.store;
            break;
        }
        case LibraryDialog::erase: slots[focusedPreset()].reset(); break;
        case LibraryDialog::importReplace:
            if (!pendingImport) return;
            slots[focusedPreset()]=std::move(pendingImport);
            libraryMessage=L"Imported  "+wideText(slots[focusedPreset()]->name);
            libraryDialog=LibraryDialog::importUsb;
            usbAccessUntil=GetTickCount64()+450;
            break;
        case LibraryDialog::exportUsb:
            if (!slots[exportRow]) { libraryDialog=dialog; return; }
            exportPath=presetUsb/usbDirectory/filename(presetName,bankIndex);
            if (fs::exists(exportPath) && (setup.preferences&2)) {
                libraryDialog=LibraryDialog::exportReplace;
                return;
            }
            [[fallthrough]];
        case LibraryDialog::exportReplace: {
            auto exported=*slots[exportRow];
            exported.name=presetName;
            writeSceneFile(exportPath,exportPreset(exported,exportRow));
            usbAccessUntil=GetTickCount64()+450;
            return;
        }
        default: return;
        }
        ++presetRevision;
    } catch (const std::exception& e) {
        libraryMessage=wideText(e.what());
        libraryDialog=LibraryDialog::error;
    }
}
void Rack::editLibrary(int enc,int steps,bool push,x32::Mixer& m) {
    const bool dpPage=page==rackart::libraryKey && tab==3;
    if (dpPage && libraryDialog!=LibraryDialog::dpName) {
        if (libraryDialog==LibraryDialog::none) editDp48(enc,steps,push);
        else if (push && (enc==0 || enc==5)) libraryDialog=LibraryDialog::none;
        return;
    }
    const int bankIndex = dpPage ? 0 : libraryBank();
    auto turn=[&](int& n,int last) { n=std::clamp(n+steps,0,last); };
    auto& t=libraryTabs[bankIndex];
    auto& slots=presets[bankIndex];
    auto name=[&](const std::string& initial) {
        presetName=initial;
        presetCaret=int(initial.size());
        presetAlphabet=presetLetter=0;
    };
    try {
        if (dpPage || libraryDialog==LibraryDialog::name || libraryDialog==LibraryDialog::exportUsb) {
            bool exporting=libraryDialog==LibraryDialog::exportUsb;
            if (exporting && enc==0) {
                if (!push) turn(exportRow,99);
                if (slots[exportRow]) name(slots[exportRow]->name);
            } else if (exporting && enc==2 && !usbItems.empty()) {
                if (!push) turn(usbRow,int(usbItems.size())-1);
                else if (usbItems[usbRow].folder) {
                    usbDirectory=(usbDirectory/usbItems[usbRow].name).lexically_normal();
                    if (usbDirectory==L".") usbDirectory.clear();
                    listPresetUsb();
                }
            } else if (enc==1 && push) confirmLibrary(false,m);
            else if (enc==3) {
                if (!push) presetCaret=moveCaret(presetName,presetCaret,steps);
                else if (presetCaret) {
                    int previous=moveCaret(presetName,presetCaret,-1);
                    presetName.erase(previous,presetCaret-previous);
                    presetCaret=previous;
                }
            } else if (enc==4) {
                if (!push) turn(presetLetter,int(std::char_traits<char>::length(alphabets[presetAlphabet]))-1);
                else if (presetName.size()<(dpPage ? Dp48Config::nameLength : 32)) presetName.insert(presetCaret++,1,alphabets[presetAlphabet][presetLetter]);
            } else if (enc==5) {
                if (push) confirmLibrary(true,m);
                else {turn(presetAlphabet,2); presetLetter=0;}
            }
            return;
        }
        if (libraryDialog==LibraryDialog::importUsb) {
            if (enc==1 && push) confirmLibrary(false,m);
            else if (enc==0 && !usbItems.empty()) {
                if (!push) turn(usbRow,int(usbItems.size())-1);
                else {
                    auto item=usbItems[usbRow];
                    if (item.folder) {
                        usbDirectory=(usbDirectory/item.name).lexically_normal();
                        if (usbDirectory==L".") usbDirectory.clear();
                        listPresetUsb();
                        libraryMessage.clear();
                    } else {
                        auto file=presetUsb/usbDirectory/item.name;
                        pendingImport=std::make_shared<Preset>(importPreset(readSceneFile(file),PresetBank(bankIndex)));
                        libraryDialog=LibraryDialog::importReplace;
                        if (!slots[focusedPreset()] || !(setup.preferences&2)) confirmLibrary(true,m);
                    }
                }
            }
            return;
        }
        if (libraryDialog!=LibraryDialog::none) {
            int cancel=profile==lcd::Profile::v4_13 ? 0 : 1;
            if (push && (enc==cancel || enc==5)) confirmLibrary(enc==5,m);
            return;
        }
        if (channelUtility && enc >= 4) {
            if (!push) return;
            if (enc == 4) {
                copiedChannel = capturePreset(PresetBank::channel, displayStrip, m, setup,
                                             tab >= 2 && tab <= 4 ? 1 << tab : 63);
            } else if (copiedChannel) {
                recallPreset(*copiedChannel, PresetBank::channel, displayStrip, channelScope(), m, setup,
                    profile==lcd::Profile::v4_13 ? PresetScopeLayout::v413 : PresetScopeLayout::classic);
                syncSource(m);
            }
            return;
        }
        switch (enc) {
        case 0:
            if (channelUtility && tab >= 2 && tab <= 4) return;
            if (bankIndex==1) { if (!push) turn(fxSlot,7); }
            else if (bankIndex==2 && profile==lcd::Profile::v4_13) {
                if (push) routingRecall413^=1<<routingScopeRow413;
                else turn(routingScopeRow413,7);
            } else if (push) t.scope^=1<<t.scopeRow;
            else turn(t.scopeRow,5);
            return;
        case 1:
            t.focus=1;
            if (!push) turn(t.load,99);
            else if (slots[t.load]) {
                libraryDialog=LibraryDialog::load;
                if (!(setup.preferences&1)) confirmLibrary(true,m);
            }
            return;
        case 2:
            t.focus=2;
            if (!push) turn(t.store,99);
            else if (bankIndex!=0 || displayStrip<dcaStrip) {
                const auto& p=slots[t.store];
                name(p ? p->name : bankIndex==0 && !setup.strips[displayStrip].name.empty() ?
                     setup.strips[displayStrip].name : "Preset "+std::to_string(t.store+1));
                libraryDialog=LibraryDialog::name;
            }
            return;
        case 3:
            if (!push && !channelUtility && profile==lcd::Profile::v4_13) {
                auto& row=t.focus==2 ? t.store : t.load;
                turn(row,99);
            }
            if (push && slots[focusedPreset()]) {
                libraryDialog=LibraryDialog::erase;
                if (!(setup.preferences&2)) confirmLibrary(true,m);
            }
            return;
        case 4: case 5:
            if (!push || (enc==5 && !slots[focusedPreset()])) return;
            usbDirectory.clear();
            listPresetUsb();
            libraryMessage.clear();
            exportRow=focusedPreset();
            if (enc==5) name(slots[exportRow]->name);
            libraryDialog=enc==4 ? LibraryDialog::importUsb : LibraryDialog::exportUsb;
            return;
        }
    } catch (const std::exception& e) {
        pendingImport.reset();
        libraryMessage=wideText(e.what());
        libraryDialog=LibraryDialog::error;
    }
}

namespace {
void processIcon(lcd::Canvas& c,int x,int y,int index,DWORD color) {
    int w=index==3 ? 41 : 21;
    c.panel(x,y,w,16,color,3);
    c.box(x+2,y+2,w-4,12,c.colors.controlTrack);
    if (index==0) c.text(L"Δt",x,y,w,15,12,color,true);
    else if (index==3) {
        constexpr int curve[]={9,7,5,6,9,10,8,7,7,5};
        for (int i=1;i<10;++i) c.line(x+3+(i-1)*4,y+curve[i-1],x+3+i*4,y+curve[i],color);
    } else {
        int bend=index==1 ? 8 : 10;
        c.line(x+3,y+13,x+bend,y+(index==2 ? 8 : 5),color,2);
        c.line(x+bend,y+(index==2 ? 8 : 5),x+w-3,y+3,color,2);
    }
}
void actionIcon(lcd::Canvas& c,int index,bool clipboard=false) {
    int x=lcd::frame413::columnLeft(index)+13,y=405;
    c.ellipse(x,y,36,36,c.colors.face,c.colors.ink);
    if (clipboard) {
        c.box(x+8,y+7,15,20,c.colors.ink);
        c.box(x+10,y+9,11,16,c.colors.face);
        c.box(x+15,y+12,14,18,c.colors.ink);
        c.box(x+17,y+14,10,14,c.colors.face);
        int tip=y+(index==4 ? 17 : 24), tail=y+(index==4 ? 25 : 16);
        c.line(x+22,tail,x+22,tip,c.colors.ink,2);
        c.line(x+19,(tip+tail)/2,x+22,tip,c.colors.ink);
        c.line(x+25,(tip+tail)/2,x+22,tip,c.colors.ink);
        return;
    }
    if (index==3) {
        c.line(x+10,y+10,x+26,y+26,c.colors.ink,4);
        c.line(x+26,y+10,x+10,y+26,c.colors.ink,4);
        return;
    }
    c.box(x+8,y+7,17,18,c.colors.ink);
    c.box(x+12,y+9,9,5,c.colors.face);
    c.box(x+11,y+17,11,6,c.colors.face);
    bool down=index==1 || index==4;
    int tip=y+(down ? 30 : 17),tail=y+(down ? 18 : 29),d=down ? -5 : 5;
    c.line(x+25,tail,x+25,tip,c.colors.ink,3);
    c.line(x+20,tip+d,x+25,tip,c.colors.ink,2);
    c.line(x+25,tip,x+30,tip+d,c.colors.ink,2);
}
}
void Rack::drawHomeLibrary413(lcd::Canvas& c) const {
    using namespace lcd;
    const auto& t=libraryTabs[0];
    const bool section=tab>=2 && tab<=4;
    const int scope=channelScope(), row=section ? tab : t.scopeRow;
    constexpr const wchar_t* labels[]={L"HA Config",L"Name / Icon",L"Gate",L"Compressor",L"Equalizer",L"Sends / Main"};
    c.box(0,81,135,27,c.colors.amber);
    c.text(L"UTILITY",0,81,135,27,type413::heading,c.colors.ink);
    c.box(138,81,662,27,c.colors.tab);
    c.text(L"Preset Library",138,81,662,27,type413::heading,c.colors.paper);
    c.box(7,116,148,24,c.colors.tab);
    c.text(L"RECALL SCOPE",6,115,148,25,type413::caption,c.colors.paper);
    for (int i=0;i<6;++i) {
        const int y=146+i*29;
        listRowFrame413(c,7,y,148,27,i==row,false);
        c.box(14,y+8,11,11,c.colors.border);
        c.box(16,y+10,7,7,(scope&(1<<i)) ? c.colors.amber : c.colors.tab);
        c.text(labels[i],32,y,117,27,type413::label,c.colors.paper,true);
    }
    const int selected=focusedPreset();
    constexpr int rows=11;
    const int first=std::clamp(selected-rows/2,0,int(presets[0].size())-rows);
    for (int i=0;i<rows;++i) {
        const int slot=first+i,y=117+i*24;
        const auto& preset=presets[0][slot];
        listRowFrame413(c,164,y,397,23,slot==selected,slot==selected);
        c.text(number(slot),168,y,36,23,type413::value,c.colors.paper);
        if (!preset) continue;
        c.text(wideText(preset->name),209,y,190,23,type413::label,c.colors.paper,true);
        constexpr int iconX[]={389,416,442,470,515};
        if (preset->flags&(1<<8)) c.text(L"▷",360,y,24,23,type413::value,
                                         (preset->flags&1) ? c.colors.paper : c.colors.border);
        for (int k=0;k<5;++k) {
            const int mask=2<<k;
            if (preset->flags&(mask<<8))
                processIcon(c,iconX[k],y+3,k,(preset->flags&mask) ? c.colors.paper : c.colors.border);
        }
    }
    c.box(571,226,221,94,c.colors.tab);
    c.box(578,257,207,54,c.colors.background);
    c.text(L"COPIED CHANNEL",571,230,221,24,type413::heading,c.colors.paper);
    c.text(copiedChannel ? wideText(copiedChannel->name) : L"Nothing to paste",
           578,268,207,40,type413::label,c.colors.paper);
    Encoders encoders{};
    constexpr const wchar_t* shortNames[]={L"HA",L"Name",L"Gate",L"Dyn",L"EQ",L"Sends"};
    if (!section) encoders[0]={L"Select",shortNames[row],L"Scope",-1,bool(scope&(1<<row))};
    encoders[1]={L"Scroll",number(t.load),L"Load Preset"};
    encoders[2]={L"Scroll",number(t.store),L"Save Preset"};
    encoders[1].turnIcon=encoders[2].turnIcon=ActionIcon::select;
    encoders[3].button=L"Delete";
    encoders[4].button=L"Copy";
    encoders[5].button=L"Paste";
    for (auto& e:encoders) e.capitalizeLabels();
    footer413(c,encoders);
    c.actionIcon413(466,430,ActionIcon::cancel);
    for (int i=4;i<6;++i) {
        const int x=(2*i+1)*800/12-12;
        c.box(x-4,418,21,21,c.colors.paper);
        c.box(x-1,421,15,15,c.colors.well);
        c.box(x+3,425,21,21,c.colors.paper);
        if (i==4) c.box(x+6,428,15,15,c.colors.well);
    }
}
namespace {
constexpr const wchar_t* channelRecall[]={L"HA Config",L"Name/Icon",L"Gate",L"Compressor",L"Equalizer",L"Sends/Main"};
constexpr const wchar_t* routingRecall[]={L"Channel In",L"AES50 Out",L"Card Out",L"XLR Out",L"Out Patch",L"Aux Patch",L"P16 Patch",L"User Slots"};
constexpr const wchar_t* dpScopes[]={L"Group Name",L"Group Assign",L"Chan Level",L"Chan Pan"};

}

void Rack::drawPresetBank413(Gdiplus::Graphics& g,lcd::Canvas& c,const Mixer& m) const {
    using namespace lcd;
    const auto& t=libraryTabs[tab];
    const auto& slots=presets[tab];
    const bool fx=tab==1, routing=tab==2;
    const int row=fx ? fxSlot : routing ? routingScopeRow413 : t.scopeRow;
    const int scope=routing ? routingRecall413 : t.scope;
    auto label=[&](int i)->wstring {
        if (fx) return L"Effect "+std::to_wstring(i+1);
        return routing ? routingRecall[i] : channelRecall[i];
    };
    const auto& p=c.colors;
    c.heading413(8,88,146,fx ? L"SELECT FX SLOT" : routing ? L"RECALL ROUTING" : L"RECALL SCOPE");
    for (int i=0;i<(fx || routing ? 8 : 6);++i)
        c.choice413(8,119+i*24,146,label(i),fx ? i==fxSlot : bool(scope&(1<<i)),i==row,fx);

    constexpr int left=164, top=118, height=252, rows=9, nameLeft=left+41;
    const int right=fx ? 537 : routing ? 476 : 638;
    const int selected=focusedPreset();
    const int first=std::clamp(selected-rows/2,0,int(slots.size())-rows);
    c.box(left-4,88,right-left+8,top+height+4-88,p.tab);
    c.heading413(left,89,right-left,L"PRESET LIBRARY");
    Table413 grid{c,left,top,height,rows,first,selected,selected};
    for (int i=0;i<rows;++i) {
        const int n=first+i;
        const auto& preset=slots[n];
        const wstring name=preset ? wideText(preset->name) : L"";
        const DWORD ink=n==selected ? p.effectTitle : p.paper;
        if (routing) grid.row(i,{nameLeft,right},{number(n),name},true,ink);
        else if (fx) {
            const auto* effect=preset ? preset->effect.get() : nullptr;
            grid.row(i,{nameLeft,386,right},{number(n),name,effect ? effectTypes[effect->type].name : L""},true,ink);
        } else {
            constexpr int symbolsLeft=452;
            grid.row(i,{nameLeft,symbolsLeft,right},{number(n),name,L""},true,ink);
            if (!preset) continue;
            constexpr Stage stages[]={Stage::input,Stage::delay,Stage::lowCut,Stage::gate,Stage::eq,Stage::dynamics};
            for (int k=0;k<int(std::size(stages));++k) {
                if (!(preset->flags&(256<<k))) continue;
                stageSymbol(c,stages[k],symbolsLeft+8+k*29,top+i*height/rows+5,21,17,
                            preset->flags&(1<<k) ? ink : p.choiceField);
            }
        }
    }
    if (fx) {
        constexpr int x=550,w=242;
        c.box(x,88,w,286,p.choiceField);
        auto card=[&](int y,const wchar_t* title,const Mixer::Effect* effect) {
            c.heading413(x,y,w,title,true);
            c.box(x+3,y+25,w-6,113,p.well);
            if (!effect) return;
            const auto& type=effectTypes[effect->type];
            c.text(type.name,x+4,y+25,w-8,23,type413::label,p.paper);
            drawEffectThumbnail(g,c,*effect,x+13,y+50,w-26,61,true);
            if (type.libraryCaption)
                c.text(type.libraryCaption,x+4,y+113,w-8,22,type413::label,p.choiceField);
        };
        card(88,L"CURRENT EFFECT",&m.effects[fxSlot]);
        card(232,L"REPLACE WITH",slots[selected] ? slots[selected]->effect.get() : nullptr);
    }
    Encoders keys{};
    constexpr const wchar_t* shortChannel[]={L"HA",L"Name",L"Gate",L"Dyn",L"EQ",L"Sends"};
    constexpr const wchar_t* shortRouting[]={L"IN",L"AES50",L"Card",L"XLR",L"Out",L"Aux",L"P16",L"User"};
    keys[0]={L"Select",fx ? L"FX "+std::to_wstring(row+1) : routing ? shortRouting[row] : shortChannel[row],fx ? L"" : L"Scope",-1,!fx && bool(scope&(1<<row))};
    keys[1]={L"Scroll",{},L"Load Preset"};
    keys[2]={L"Scroll",{},L"Save Preset"};
    keys[3]={L"Scroll",{},L"Delete"};
    for (int i=1;i<=3;++i) keys[i].turnIcon=ActionIcon::select;
    if (!presetUsb.empty()) {keys[4].button=L"Import";keys[5].button=L"Export";}
    for (auto& key:keys) key.button=uppercase(key.button);
    footer413(c,keys);
}

void Rack::editDp48(int enc,int steps,bool push) {
    auto& d=setup.dp48;
    auto& group=d.assign[dpLane];
    auto& linked=d.link[dpLane/2];
    auto assign=[&](int value) {
        group=value;
        if (linked) d.assign[dpLane^1]=value;
    };
    switch (enc) {
    case 0:
        if (!push) dpGroup=std::clamp(dpGroup+steps,0,d.groups-1);
        else {
            presetName=d.names[dpGroup];
            presetCaret=int(presetName.size());
            presetAlphabet=presetLetter=0;
            libraryDialog=LibraryDialog::dpName;
        }
        break;
    case 1:
        if (!push) assign(std::clamp(group+steps,0,d.groups));
        else {
            linked=!linked;
            if (linked) d.assign[dpLane^1]=group;
        }
        break;
    case 2: case 3:
        if (push) assign(group==dpGroup+1 ? 0 : dpGroup+1);
        else {
            int row=dpLane/bankSize,col=dpLane%bankSize;
            if (enc==2) col=std::clamp(col+steps,0,bankSize-1);
            else row=std::clamp(row+steps,0,d.lanes/bankSize-1);
            dpLane=row*bankSize+col;
        }
        break;
    case 4:
        if (!push) dpScopeRow=std::clamp(dpScopeRow+steps,0,3);
        else if (dpScopeRow==1 && (d.scope&2)) d.scope&=1;
        else d.setScope(d.scope^(1<<dpScopeRow));
        break;
    case 5:
        if (!push) d.port=std::clamp(d.port+steps,0,1);
        else {
            libraryMessage=L"No DP48 connected on AES50 "+wstring(d.port ? L"B" : L"A");
            libraryDialog=LibraryDialog::error;
        }
        break;
    }
}

namespace {
void drawPersonalMonitor(lcd::Canvas& c,int x,int y) {
    const auto& p=c.colors;
    constexpr int width=175,height=94;
    c.panel(x,y+3,width,height,p.tab,9);
    c.panel(x+1,y,width-2,height-3,p.border,8);
    c.panel(x+5,y+4,width-10,height-12,p.well,6);
    c.line(x+10,y+6,x+width-11,y+6,p.face);
    for (int corner:{10,width-14}) {
        c.ellipse(x+corner,y+9,4,4,p.ink,p.tab);
        c.ellipse(x+corner,y+79,4,4,p.ink,p.tab);
    }

    // The two mix sections flank the display and the group keys.
    for (int side=0;side<2;++side) {
        const int cx=x+13+side*123;
        c.text(side ? L"B" : L"A",cx,y+6,27,13,10,p.choiceField,true);
        for (int row=0;row<2;++row) {
            const int cy=y+18+row*23;
            c.ellipse(cx+4,cy,20,20,p.border,p.ink);
            c.ellipse(cx+7,cy+3,14,14,p.tab,p.choiceField);
            c.line(cx+14,cy+9,cx+17,cy+4,p.paper,1.5f);
            const int keyX=side ? cx-11 : cx+27;
            c.box(keyX,cy+2,9,7,p.ink);
            c.box(keyX+1,cy+3,7,3,p.eqFill);
            c.box(keyX,cy+12,9,6,p.tab);
            c.line(keyX+2,cy+14,keyX+7,cy+14,p.border);
        }
    }
    c.box(x+54,y+10,66,34,p.ink);
    c.box(x+57,y+13,60,28,p.tab);
    c.box(x+59,y+15,56,8,p.eqFill);
    c.box(x+61,y+17,18,4,p.effectTitle);
    c.line(x+94,y+19,x+111,y+19,p.ink);
    for (int i=0;i<6;++i) {
        const int bar=5+(i%3)*3;
        c.box(x+62+i*8,y+37-bar,4,bar,i==4 ? p.amber : p.statusReady);
    }
    for (int i=0;i<6;++i) {
        const int bx=x+51+i*13;
        c.panel(bx,y+48,10,8,p.ink,2);
        c.box(bx+1,y+49,8,4,i==0 ? p.effectTitle : p.border);
        c.line(bx+2,y+59,bx+7,y+59,p.face);
    }
    c.line(x+10,y+65,x+width-11,y+65,p.border);
    for (int key=0;key<x32::Dp48Config::groups;++key) {
        const int kx=x+11+key*13;
        c.panel(kx,y+70,10,11,p.ink,2);
        c.box(kx+1,y+71,8,7,p.choiceField);
        c.box(kx+3,y+69,4,2,p.eqFill);
    }
}
}

void Rack::drawDp48(lcd::Canvas& c,const Mixer& m) const {
    using namespace lcd;
    const auto& d=setup.dp48;
    const auto& p=c.colors;
    constexpr int left=11,groupRight=163,groupsY=123,groupsH=264;
    c.heading413(left,87,530,L"AES50 PERSONAL MONITORING REMOTE CONFIGURATION");
    Table413 groups{c,left,groupsY,groupsH,d.groups,0,dpGroup,dpGroup,p.face};
    for (int i=0;i<d.groups;++i)
        groups.row(i,{left+33,groupRight},{std::to_wstring(i+1),wideText(d.names[i])},true,
                   i==dpGroup ? p.effectTitle : p.paper);

    constexpr int banks=x32::Dp48Config::lanes/bankSize, matrixX=300, matrixY=192, pitch=30;
    const int base=4+banks*d.port;
    const int code=m.bankSource(m.digital[base+dpLane/bankSize],dpLane%bankSize);
    const int index=outputPatchIndex(code);
    constexpr int bankX=174,bankWidth=120,headingTop=137,linePitch=16;
    c.text(d.port ? L"AES B" : L"AES A",bankX,headingTop,bankWidth,21,type413::label,p.paper);
    c.text(L"OUTPUT",bankX,headingTop+linePitch,bankWidth,21,type413::label,p.paper);
    bracketHeading413(c,bankX,headingTop+2*linePitch,bankWidth,L"BANKS",49,type413::label);

    constexpr int cardY=116,cardHeight=70,cardWidth=pitch*bankSize,half=cardWidth/2;
    constexpr int iconX=matrixX+half,iconSize=52,stripe=9;
    c.box(iconX,cardY,half,cardHeight,p.border);
    c.box(iconX+1,cardY+1,half-2,cardHeight-2,p.background);
    std::array<std::wstring,3> labels{};
    if (index>=0) {
        const auto& route=m.outputs[index];
        labels[0]=route.signal>=busOut && route.signal<matrixOut
            ? L"Mix Bus "+std::to_wstring(route.signal-busOut+1) : signalName(route.signal);
        labels[1]=tapName(route.tap);
        if (route.signal>=busOut && route.signal<listenL) {
            const int strip=route.signal>=directOut ? route.signal-directOut : busStrip+route.signal-busOut;
            const auto& tag=setup.strips[strip];
            labels[2]=wideText(tag.name);
            c.stripIcon(tag.icon,Gdiplus::Rect(iconX+(half-stripe-iconSize)/2,cardY+(cardHeight-iconSize)/2,iconSize,iconSize),true);
            c.box(iconX+half-stripe-2,cardY+2,stripe,cardHeight-4,lcd::stripColors[tag.color%8]);
        }
    } else labels[0]=patchSourceName(code);
    const Table413 sourceCard{c,matrixX,cardY,cardHeight,int(labels.size()),0,-1,-1};
    for (int row=0;row<sourceCard.rows;++row)
        sourceCard.row(row,{iconX},{labels[row]});
    for (int r=0;r<banks;++r) {
        const int y=matrixY+r*32;
        c.text(bankName(m.digital[base+r],0,bankSize,profile,L"Out "),bankX,y,bankWidth,28,type413::label,p.paper);
        for (int col=0;col<bankSize;col+=2) {
            const int first=r*bankSize+col, x=matrixX+col*pitch;
            constexpr int cell=27;
            const bool linked=d.link[first/2]!=0;
            if (linked) c.box(x,y,pitch+cell,cell,p.border);
            for (int side=0;side<2;++side) {
                const int n=first+side, laneX=x+side*pitch;
                const bool assigned=d.assign[n]==dpGroup+1;
                if (linked) {
                    // A shared frame spans both lanes; each keeps its group and cursor.
                    const int start=side ? laneX : laneX+1;
                    const int end=side ? laneX+cell-1 : laneX+pitch;
                    c.box(start,y+1,end-start,cell-2,assigned ? p.selectedTap : p.tab);
                    if (n==dpLane) c.outline(laneX,y,cell,cell,p.amber);
                } else listRowFrame413(c,laneX,y,cell,cell,n==dpLane,assigned);
                if (d.assign[n]) c.text(std::to_wstring(d.assign[n]),laneX,y,cell,cell,type413::label,p.paper);
            }
        }
    }
    c.text(L"DP48",550,82,242,37,29,p.paper,true);
    drawPersonalMonitor(c,584,122);
    c.heading413(551,235,123,L"SCOPE");
    for (int i=0;i<4;++i)
        c.choice413(551,267+i*26,123,dpScopes[i],bool(d.scope&(1<<i)),i==dpScopeRow);
    constexpr int hintX=676,hintWidth=122,hintY=254,hintPitch=19;
    c.text(L"Push to broadcast",hintX,hintY,hintWidth,hintPitch,type413::detail,p.paper);
    c.text(L"to all connected",hintX,hintY+hintPitch,hintWidth,hintPitch,type413::detail,p.choiceField);
    c.text(L"DP48",hintX+17,hintY+2*hintPitch,35,hintPitch,type413::detail,p.paper);
    c.text(L"on port:",hintX+55,hintY+2*hintPitch,52,hintPitch,type413::detail,p.choiceField,true);
    slotSelector413(c,685,322,104,2,d.port,[](int port){return port ? L"AES B" : L"AES A";});

    Encoders keys{};
    keys[0]={L"Scroll",{},L"EDIT"};
    keys[0].turnIcon=ActionIcon::select;
    keys[1]={L"Group",{},L"LINK",-1,bool(d.link[dpLane/2])};
    keys[2]={L"Select",{},L"ASSIGN"};
    keys[2].turnIcon=ActionIcon::horizontal;
    keys[3]={L"Select",{},L"ASSIGN"};
    keys[3].turnIcon=ActionIcon::select;
    constexpr const wchar_t* shortScope[]={L"Name",L"Assign",L"Level",L"Pan"};
    keys[4]={L"Select",shortScope[dpScopeRow],L"SCOPE",-1,bool(d.scope&(1<<dpScopeRow))};
    keys[5]={L"A/B",d.port ? L"AES B" : L"AES A",L"BROADCAST"};
    footer413(c,keys);
}
void Rack::drawLibrary(Gdiplus::Graphics& g,lcd::Canvas& c,const x32::Mixer& m) const {
    const int bankIndex = libraryBank();
    using namespace lcd;
    constexpr const wchar_t* buttons[]={L"",L"Load Preset",L"Save Preset",L"Delete",L"Import",L"Export"};
    const bool home413=channelUtility && profile==Profile::v4_13;
    if (profile==Profile::v4_13) {
        if (home413) drawHomeLibrary413(c);
        else if (tab==3) drawDp48(c,m);
        else drawPresetBank413(g,c,m);
        if (libraryDialog!=LibraryDialog::none) drawLibraryDialog(c);
        return;
    }
    if (!channelUtility) {
        drawTabs(c);
        c.pageBody();
    } else {
        c.panel(2,178,795,213);
        c.box(5,180,789,26,c.colors.border);
        c.text(L"preset",5,180,789,25,18,c.colors.paper,true,false,true);
    }
    const int offset = channelUtility ? 110 : 0;
    const bool section = channelUtility && tab >= 2 && tab <= 4;
    const auto& t=libraryTabs[bankIndex];
    const auto& slots=presets[bankIndex];
    if (bankIndex==1) {
        c.text(L"Effects Slot",12,99,121,20,15,c.colors.textInk,true,true);
        for (int i=0;i<8;++i) {
            int y=120+i*29;
            if (i==fxSlot) c.box(10,y,125,29,c.colors.amber);
            c.box(14,y+3,19,21,c.colors.well);
            c.text(std::to_wstring(i+1),14,y+3,19,20,14,c.colors.paper,true);
            drawEffectThumbnail(g,c,m.effects[i],36,y+1,96,26,true);
        }
        c.text(effectTypes[m.effects[fxSlot].type].name,9,355,126,31,14,c.colors.textInk,true);
    } else {
        c.text(L"Recall Scope",12,101+offset,122,22,15,c.colors.textInk,true,true);
        for (int i=0;i<6;++i) {
            int y=128+offset+i*18;
            if (i==(section ? tab : t.scopeRow)) {c.box(10,y-1,125,20,c.colors.amber); c.box(12,y+1,121,16,c.colors.paper);}
            c.check(15,y+1,scopes[bankIndex==2][i],((section ? channelScope() : t.scope)&(1<<i))!=0,118);
        }
    }
    c.panel(136,96+offset,537,289-offset,c.colors.libraryFrame,6);
    c.text(L"Preset Library",145,97+offset,440,20,15,c.colors.paper,true,true);
    c.box(143,118+offset,521,258-offset,c.colors.face);
    c.box(145,120+offset,517,254-offset,c.colors.libraryInterior);
    int rows=channelUtility ? 7 : 13;
    int selected=focusedPreset(),top=std::clamp(selected-rows/2,0,100-rows);
    for (int i=0;i<rows;++i) {
        int row=top+i,y=122+offset+i*19;
        bool highlight=row==selected;
        if (highlight) c.box(148,y,244,18,c.colors.amber);
        c.text(number(row),149,y,38,18,14,highlight ? c.colors.textInk : c.colors.paper,true);
        auto& p=slots[row];
        if (!p) continue;
        c.text(wideText(p->name),192,y,200,18,14,highlight ? c.colors.textInk : c.colors.paper,true,true);
        if (!bankIndex) {
            constexpr int bits[]={1,2,3,4,5},places[]={436,470,504,539,604};
            for (int k=0;k<5;++k) if (p->flags&(256<<bits[k]))
                processIcon(c,places[k],y+1,k,(p->flags&(1<<bits[k])) ? c.colors.amber : c.colors.border);
        } else if (bankIndex==1) {
            auto fx=std::find_if(std::begin(effectTypes),std::end(effectTypes),[&](const auto& e){return e.flags==p->flags;});
            if (fx!=std::end(effectTypes)) c.text(fx->name,397,y,228,18,13,c.colors.face,false,true);
        }
    }
    c.text(L"▲",633,120+offset,23,17,14,c.colors.paper);
    c.panel(637,139+offset+top*(189-offset)/(100-rows),15,31,c.colors.face,6);
    c.text(L"▼",633,354,23,17,14,c.colors.paper);
    std::array<Encoder,6> knobs{};
    if (libraryDialog==LibraryDialog::none) {
        for (int i=0;i<6;++i) {
            knobs[i].button=buttons[i];
            if (channelUtility) {
                constexpr const wchar_t* shortScope[]={L"HA",L"Config",L"Gate",L"Dyn",L"EQ",L"Sends"};
                int row=section ? tab : t.scopeRow;
                if (i==0) knobs[i]={L"Select",shortScope[row],L"Scope",row/5.f,bool(channelScope()&(1<<row))};
                if (i==1 || i==2) {
                    knobs[i].name=L"Scroll";
                    knobs[i].position=(i==1 ? t.load : t.store)/99.f;
                }
                if (i==4) knobs[i].button=L"Copy";
                if (i==5) knobs[i].button=L"Paste";
            }
            c.encoder(i,knobs[i]);
            if (i && (!channelUtility || i>=3)) actionIcon(c,i,channelUtility && i>=4);
        }
        return;
    }
    drawLibraryDialog(c);
}

void Rack::drawLibraryDialog(lcd::Canvas& c) const {
    using namespace lcd;
    const bool dpName=libraryDialog==LibraryDialog::dpName;
    Encoders knobs{};
    const int bankIndex=dpName || (page==rackart::libraryKey && tab==3) ? 0 : libraryBank();
    const auto& t=libraryTabs[bankIndex];
    const auto& slots=presets[bankIndex];
    int selected=t.focus==2 ? t.store : t.load;
    bool importing=libraryDialog==LibraryDialog::importUsb,exporting=libraryDialog==LibraryDialog::exportUsb;
    bool naming=dpName || libraryDialog==LibraryDialog::name || exporting;
    wstring title;
    switch (libraryDialog) {
    case LibraryDialog::load: title=L"Load Preset "+number(t.load)+L"   "+wideText(slots[t.load]->name)+L"?"; break;
    case LibraryDialog::dpName: title=L"Group "+number(dpGroup); break;
    case LibraryDialog::name: title=L"Save Preset "+number(t.store); break;
    case LibraryDialog::overwrite: title=L"Overwrite Preset "+number(t.store)+L"?"; break;
    case LibraryDialog::erase: title=L"Delete Preset "+number(selected)+L"?"; break;
    case LibraryDialog::importUsb: title=L"Import Preset from USB Drive"; break;
    case LibraryDialog::importReplace: title=L"Import and replace Preset "+number(selected)+L"?"; break;
    case LibraryDialog::exportUsb: title=L"Export Preset to USB Drive"; break;
    case LibraryDialog::exportReplace: title=L"Overwrite "+exportPath.filename().wstring()+L"?"; break;
    case LibraryDialog::error: title=libraryMessage; break;
    default: break;
    }
    c.panel(103,143,594,226,c.colors.border);
    c.panel(107,147,586,218,c.colors.well);
    c.text(title,116,153,568,35,20,c.colors.paper,true);
    if (importing || exporting) {
        c.text(L"USB / "+usbDirectory.generic_wstring(),121,190,554,22,15,c.colors.face,false,true);
        if (importing) {
            int first=std::max(0,usbRow-3);
            for (int i=first;i<std::min(first+5,int(usbItems.size()));++i) {
                int y=215+(i-first)*20;
                if (i==usbRow) c.box(124,y,551,20,c.colors.amber);
                c.text(usbItems[i].name.wstring()+(usbItems[i].folder ? L" /" : L""),
                       131,y,534,20,15,i==usbRow ? c.colors.textInk : c.colors.paper,false,true);
            }
            if (usbItems.empty()) c.text(L"(empty)",126,225,540,32,16,c.colors.face);
            c.text(libraryMessage,122,327,552,27,15,c.colors.paper);
            knobs[0]={L"File",{},L"Select"};
        } else {
            c.text(L"Preset "+number(exportRow)+(slots[exportRow] ? L"   "+wideText(slots[exportRow]->name) : L"   (empty)"),
                   122,215,552,26,17,c.colors.paper);
            knobs[0]={L"Preset",number(exportRow),L"Select"};
            knobs[2]={L"Directory",usbItems.empty() ? L"/" : usbItems[usbRow].name.wstring(),L"Open"};
        }
    }
    if (naming) {
        auto draft=presetName;
        draft.insert(presetCaret,"|");
        c.box(135,248,530,38,c.colors.paper);
        c.text(wideText(draft),140,248,520,38,20,c.colors.textInk);
        c.text(wideText(alphabets[presetAlphabet]),123,302,550,30,17,c.colors.face);
        knobs[3]={L"Cursor",std::to_wstring(presetCaret),L"Delete"};
        knobs[4]={L"Character",wstring(1,alphabets[presetAlphabet][presetLetter]),L"Insert"};
        knobs[5]={L"Character Set",presetAlphabet==0 ? L"A–Z" : presetAlphabet==1 ? L"a–z" : L"0–9",exporting ? L"Export" : L"Save"};
    } else if (!importing) {
        c.ellipse(127,214,78,78,c.colors.face,c.colors.face);
        c.text(libraryDialog==LibraryDialog::error ? L"!" : L"?",126,207,80,89,60,c.colors.well,true);
        if (profile==lcd::Profile::classic)
            c.text(L"PAGE ◀   Cancel             PAGE ▶   OK",224,226,425,57,18,c.colors.paper);
        knobs[5].button=L"OK";
    }
    int cancel=profile==lcd::Profile::v4_13 && !naming && !importing ? 0 : 1;
    knobs[cancel].button=importing ? L"Exit" : L"Cancel";
    if (profile==Profile::v4_13) {
        if (!naming && !importing && libraryDialog!=LibraryDialog::error) knobs[5].button=L"Confirm";
        footer413(c,knobs);
    } else for (int i=0;i<6;++i) c.encoder(i,knobs[i]);
}

void Rack::openUsbFolders() {
    usbFoldersOpen = true;
    usbDirectory = recordingDirectory;
    libraryMessage.clear();
    try { listPresetUsb(); }
    catch (const std::exception& e) { usbItems.clear(); libraryMessage = wideText(e.what()); }
}
void Rack::editUsbFolders(int enc, int steps, bool push) {
    if (push && enc==5 && profile==lcd::Profile::v4_13) { usbFoldersOpen=false; return; }
    if (push && enc == 1) {
        if (libraryMessage.empty() && recordingDirectory != usbDirectory) {
            recordingDirectory = usbDirectory;
            if (profile==lcd::Profile::classic) {
                loadedTrack.clear();
                recordName.clear();
                recordSeconds = trackDuration = 0;
            }
            refreshTracks();
        }
        usbFoldersOpen = false;
    } else if (enc == 0 && !usbItems.empty()) {
        if (!push) usbRow = std::clamp(usbRow+steps,0,int(usbItems.size())-1);
        else {
            auto previous = usbDirectory;
            usbDirectory = (usbDirectory/usbItems[usbRow].name).lexically_normal();
            if (usbDirectory == L".") usbDirectory.clear();
            try { listPresetUsb(); libraryMessage.clear(); }
            catch (const std::exception& e) { usbDirectory = previous; libraryMessage = wideText(e.what()); }
        }
    }
}
void Rack::drawUsbFolders(lcd::Canvas& c) const {
    c.panel(106,122,588,251);
    c.text(L"Select Folder",114,127,572,26,19,c.colors.textInk,true);
    if (!presetUsb.empty()) c.text(L"USB / "+usbDirectory.generic_wstring(),121,158,558,23,16,c.colors.textInk,false,true);
    c.box(120,186,560,174,c.colors.well);
    const int top=std::clamp(usbRow-3,0,std::max(0,int(usbItems.size())-7));
    for (int i=top;i<std::min(top+7,int(usbItems.size()));++i) {
        int y=189+(i-top)*24;
        if (i==usbRow) c.box(123,y,554,23,c.colors.amber);
        c.text(usbItems[i].name.wstring(),130,y,538,23,16,i==usbRow ? c.colors.textInk : c.colors.paper,false,true);
    }
    if (usbItems.empty() || !libraryMessage.empty())
        c.text(libraryMessage.empty() ? L"(empty)" : libraryMessage,130,243,540,40,17,c.colors.paper);
    if (profile==lcd::Profile::v4_13) {
        lcd::Encoders keys{};
        keys[0]={L"Folder",{},L"OPEN"};
        keys[1].button=L"SELECT FOLDER";
        keys[5].button=L"CANCEL";
        lcd::footer413(c,keys);
        return;
    }
    for (int i=0;i<6;++i) c.encoder(i,{{},{},i==0 ? L"Open" : i==1 ? L"Select Folder" : L""});
}
