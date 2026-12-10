#include "ui/rack.h"
#include "mix_labels.h"
#include "media/audio_file.h"
#include "scene_labels.h"
#include "math_constants.h"
#include <algorithm>
#include <cmath>

namespace {
using namespace x32;
namespace fs = std::filesystem;
bool directoryRow(const fs::path& item) { return !item.has_filename() || item==L".."; }
std::wstring trackLabel(const fs::path& item) {
    if (item==L"..") return L"[..]";
    if (!item.has_filename()) return L"["+item.parent_path().filename().wstring()+L"]";
    return item.filename().wstring();
}
// Directory rows end in a separator. All track identities are relative to the mounted drive.
std::vector<fs::path> listTracks(const fs::path& root,const fs::path& directory,bool folders) {
    std::vector<fs::path> result;
    std::error_code ec;
    for (fs::directory_iterator it(root/directory,ec),end; !ec && it!=end; it.increment(ec)) {
        const auto& file=it->path();
        auto attributes=GetFileAttributesW(file.c_str());
        if (attributes==INVALID_FILE_ATTRIBUTES || (attributes&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        auto name=directory/file.filename();
        if (folders && it->is_directory(ec)) result.push_back(name/"");
        else if (it->is_regular_file(ec) && audioFileType(file)!=AudioFileType::unsupported)
            result.push_back(name);
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b) {
        return directoryRow(a)!=directoryRow(b) ? directoryRow(a) : a<b;
    });
    if (folders && !directory.empty()) result.insert(result.begin(),L"..");
    return result;
}
bool hasTap(int signal) { return signal>=mainL && signal<listenL; }
constexpr int first[] = {mainL, busOut, matrixOut, directOut, listenL, usbCardOut1, usbCardOut1+1};
constexpr const wchar_t* categories[] = {L"Main (LRC)",L"Mix Bus",L"Matrix",L"Direct Out",L"Monitor",L"Card"};
int category(int source) {
    return int(std::upper_bound(std::begin(first), std::end(first), source) - first) - 1;
}
std::wstring trimText(int halfDb) {
    wchar_t result[24];
    swprintf_s(result,L"%.1f dB",halfDb*.5);
    return result;
}
std::wstring sourceName(int source) {
    return source == usbCardOut1 ? L"Card Out 1" : signalName(source);
}
void stereoMeter(lcd::Canvas& c,int x,const wchar_t* label,const std::array<float,2>& levels) {
    c.text(label,x,124,80,24,15,c.colors.textInk,true);
    c.meterLabels(x,157,30,163,11,c.colors.textInk,true);
    for (int side=0;side<2;++side) {
        int col=x+33+side*18;
        c.meter(col,157,15,163,lcd::meterDb(levels[side]));
        c.text(side ? L"R" : L"L",col,326,15,20,12);
    }
}
}
void Rack::refreshTracks() {
    auto selected = trackRow < int(tracks.size()) ? tracks[trackRow] : std::filesystem::path{};
    const bool browse=profile==lcd::Profile::v4_13;
    tracks=presetUsb.empty() ? std::vector<std::filesystem::path>{} :
        listTracks(presetUsb,browse ? browseDirectory : recordingDirectory,browse);
    auto found=std::find(tracks.begin(),tracks.end(),selected);
    trackRow=found==tracks.end() ? 0 : int(found-tracks.begin());
}
std::filesystem::path Rack::selectedPlaybackTrack() const {
    return tracks.empty() || directoryRow(tracks[trackRow]) ? std::filesystem::path{} : tracks[trackRow];
}
std::filesystem::path Rack::nextPlaybackTrack() const {
    if (loadedTrack.empty() || presetUsb.empty()) return {};
    auto files=listTracks(presetUsb,loadedTrack.parent_path(),false);
    auto found=std::find(files.begin(),files.end(),loadedTrack);
    return found!=files.end() && ++found!=files.end() ? *found : std::filesystem::path{};
}
void Rack::recordingFinished(const std::filesystem::path& path) {
    loadedTrack=recordingDirectory/path.filename();
    refreshTracks();
    auto found=std::find(tracks.begin(),tracks.end(),loadedTrack);
    if (found!=tracks.end()) trackRow=int(found-tracks.begin());
}
void Rack::editUsb(int enc,int steps,bool push,x32::Mixer& m) {
    if (usbFoldersOpen) { editUsbFolders(enc,steps,push); return; }
    if (tab==0) {
        if (!push && enc==5 && !tracks.empty())
            trackRow=std::clamp(trackRow+steps,0,int(tracks.size())-1);
        if (!push) return;
        if (enc==5 && !usbRecording && !tracks.empty() && directoryRow(tracks[trackRow])) {
            auto item=tracks[trackRow];
            browseDirectory=item==L".." ? browseDirectory.parent_path() : item.parent_path();
            tracks.clear();
            refreshTracks();
            return;
        }
        constexpr UsbAction actions[]={UsbAction::stop,UsbAction::play,UsbAction::rewind,
            UsbAction::forward,UsbAction::record,UsbAction::playSelected};
        if (!usbRecording || enc==0) usbAction=actions[enc];
        return;
    }
    if (enc==5 && push) { m.playbackFolder=!m.playbackFolder; return; }
    if (usbRecording) return;
    auto& route=m.usbRecordRoutes[recordSide];
    if (profile==lcd::Profile::v4_13) {
        const int source=usbSourceChoice.value_or(route.signal);
        const int group=category(source);
        if (enc==0 && push && !usbPlaying && !usbPaused) openUsbFolders();
        if (enc==1 && push) {
            recordSide=1-recordSide;
            usbSourceChoice.reset();
            usbTapChoice.reset();
        } else if (enc==1) {
            auto& trim=m.usbTrimHalfDb[recordSide];
            trim=std::clamp(trim+steps,-12,48);
        } else if (enc==2 && !push) {
            const int next=std::clamp(group+steps,-1,category(std::max(int(talkOut),route.signal)));
            if (next!=group) usbSourceChoice=next<0 ? off : first[next];
        } else if (enc==3) {
            if (push) route.signal=source;
            else usbSourceChoice=std::clamp(source+steps,int(off),std::max(int(talkOut),route.signal));
        } else if (enc==4 && hasTap(source)) {
            if (push) {
                if (hasTap(route.signal)) route.setPosition(usbTapChoice.value_or(route.position()));
            } else usbTapChoice=std::clamp(usbTapChoice.value_or(route.position())+steps,0,2*int(Tap::postFader));
        }
        return;
    }
    int group=std::max(0,category(route.signal));
    if (enc==0 && push && !usbPlaying) openUsbFolders();
    if (enc==1 && push) recordSide=1-recordSide;
    if (push) return;
    if (enc==1) m.usbTrimHalfDb[recordSide]=std::clamp(m.usbTrimHalfDb[recordSide]+steps,-12,48);
    if (enc==2) {
        int next=std::clamp(group+steps,0,5);
        if (next!=group) route.signal=first[next];
    }
    if (enc==3) route.signal=std::clamp(route.signal+steps,first[group],first[group+1]-1);
    if (enc==4 && group<4) {
        route.followMute=false;
        route.tap=x32::Tap(std::clamp(int(route.tap)+steps,int(x32::Tap::preEq),int(x32::Tap::postFader)));
    }
}

void Rack::drawUsb(lcd::Canvas& c,const x32::Mixer& m,const wchar_t* elapsed) const {
    using namespace lcd;
    drawTabs(c);
    c.pageBody();
    stereoMeter(c,5,L"Record",meters.usbRecord);
    std::array<Encoder,6> knobs{};
    if (tab==0) {
        stereoMeter(c,89,L"Playback",meters.usbPlay);
        c.panel(183,109,343,262,c.colors.well);
        c.panel(196,125,317,144,c.colors.face);
        for (int x : {202,502}) for (int y : {132,258}) {
            c.ellipse(x-2,y-2,5,5,c.colors.well,c.colors.border);
            c.line(x-1,y+1,x+1,y-1,c.colors.paper);
        }
        c.box(208,138,293,33,c.colors.paper);
        c.text(recordName,212,139,285,30,16,c.colors.textInk,true);
        c.box(208,170,293,2,c.colors.border);
        c.box(208,174,293,2,c.colors.border);
        c.panel(231,181,247,62,c.colors.background);
        c.box(273,203,162,17,c.colors.face);
        for (int x : {269,438}) {
            c.ellipse(x-22,190,44,44,c.colors.paper,c.colors.ink);
            c.ellipse(x-13,199,26,26,c.colors.well,c.colors.ink);
            for (int k=0;k<6;++k) {
                double angle=k*1.0472+recordSeconds*.45;
                c.line(x+10*std::cos(angle),212+10*std::sin(angle),
                       x+17*std::cos(angle),212+17*std::sin(angle),c.colors.face,3);
            }
        }
        c.text(usbRecording ? L"● REC" : usbPlaying ? L"▶ PLAY" : L"■ STOP",192,270,135,42,22,
               usbRecording ? c.colors.recordTime : c.colors.paper,true);
        c.text(elapsed,321,270,191,42,28,c.colors.paper,true);
        const wchar_t* transport[]={L"■",L"▶",L"◀◀",L"▶▶",L"●"};
        for (int i=0;i<5;++i) {
            const bool down=i==0 ? !usbPlaying && !usbRecording : i==1 ? usbPlaying : i==4 && usbRecording;
            int x=195+i*64, y=down ? 322 : 317;
            c.panel(x,y,60,359-y,down ? c.colors.border : c.colors.face,3);
            c.line(x+3,y+3,x+55,y+3,down ? c.colors.well : c.colors.paper);
            c.text(transport[i],x,y+2,59,32,17,i==4 ? c.colors.recordButton : c.colors.textInk,true);
        }
        if (!presetUsb.empty()) c.text(L"/"+recordingDirectory.generic_wstring(),537,93,252,31,16,c.colors.textInk,true,true);
        c.box(536,128,255,247,c.colors.well);
        int start=std::clamp(trackRow-4,0,std::max(0,int(tracks.size())-9));
        for (int i=start;i<std::min(start+9,int(tracks.size()));++i) {
            int y=132+26*(i-start);
            if (i==trackRow) c.box(539,y,249,25,c.colors.amber);
            c.text(tracks[i].filename().wstring(),545,y,236,25,15,i==trackRow ? c.colors.textInk : c.colors.paper,false,true);
        }
        if (tracks.empty()) c.text(presetUsb.empty() ? L"No USB drive" : L"No audio files",540,208,246,46,16,c.colors.paper);
        const wchar_t* buttons[]={L"Stop",L"Play",L"Rewind",L"Fast Forward",L"Record",L"Play Track"};
        for (int i=0;i<6;++i) knobs[i].button=buttons[i];
        knobs[1].lit=usbPlaying;
        knobs[4].lit=usbRecording;
        knobs[5].name=L"Track";
        if (!tracks.empty()) knobs[5].value=std::to_wstring(trackRow+1);
    } else {
        const auto& route=m.usbRecordRoutes[recordSide];
        int group=std::max(0,category(route.signal));
        c.text(presetUsb.empty() ? L"No USB drive" : L"Recording Folder   /"+recordingDirectory.generic_wstring(),
               101,91,680,33,16,c.colors.textInk,true,true);
        const int xs[]={93,260,434,628,795};
        const wchar_t* titles[]={L"Input Trim",L"Category",L"Source",L"Signal Tap"};
        for (int col=0;col<4;++col) {
            c.line(xs[col],132,xs[col],376,c.colors.border);
            c.text(titles[col],xs[col],132,xs[col+1]-xs[col],24,16,c.colors.textInk,true);
        }
        for (int side=0;side<2;++side) {
            int x=100+76*side;
            c.badge(side ? L"Right" : L"Left",x,167,69,side==recordSide);
            c.dial(x+34,230,23,(m.usbTrimHalfDb[side]+12)/60.f);
            c.text(trimText(m.usbTrimHalfDb[side]),x,263,71,26,15);
            c.text(sourceName(m.usbRecordRoutes[side].signal),x,307,72,48,13);
        }
        auto item=[&](int col,int row,const std::wstring& name,bool chosen) {
            int x=xs[col]+5, y=165+row*24, width=xs[col+1]-x-6;
            if (chosen) c.box(x,y,width,23,c.colors.amber);
            c.text(name,x+5,y,width-9,23,15,c.colors.textInk,chosen,true);
        };
        for (int i=0;i<6;++i) item(1,i,categories[i],i==group);
        int start=std::clamp(route.signal-4,first[group],std::max(first[group],first[group+1]-8));
        for (int i=start;i<std::min(start+8,first[group+1]);++i) item(2,i-start,sourceName(i),i==route.signal);
        if (group<4) for (int i=1;i<=4;++i) item(3,i-1,tapName(Tap(i)),Tap(i)==route.tap);
        knobs[0].button=L"Select Folder";
        knobs[1]={L"Trim",trimText(m.usbTrimHalfDb[recordSide]),recordSide ? L"Right" : L"Left"};
        knobs[2]={L"Category",categories[group]};
        knobs[3]={L"Source",sourceName(route.signal)};
        if (group<4) knobs[4]={L"Tap",tapName(route.tap)};
        knobs[5]={{},{},L"Playback Folder",-1,m.playbackFolder};
    }
    for (int i=0;i<6;++i) c.encoder(i,knobs[i]);
}

namespace {
using namespace lcd;

void meterPair413(Canvas& c,int x,int y,int width,int height,const wchar_t* name,
                  const std::array<float,2>& levels) {
    c.panel(x,y,width,height,c.colors.well);
    c.text(name,x,y+3,width,23,type413::caption,c.colors.paper);
    const int top=y+30, span=height-55;
    c.meterLabels(x+2,top,29,span,11,c.colors.paper,true);
    const int lane=(width-38)/2;
    for (int side=0;side<2;++side) {
        const int col=x+32+side*lane;
        c.levelCells413(col,top,lane-2,span,meterDb(levels[side]),LevelScale413::home);
        c.text(side ? L"R" : L"L",col,top+span,lane-2,19,type413::scale,c.colors.paper);
    }
}
std::wstring usbSignalName(int signal) {
    return signal==usbCardOut1 ? sourceName(signal) : outputSignalName413(signal);
}
std::wstring usbTapLabel(int position) {
    constexpr const wchar_t* taps[]={L"IN/LC",L"PreEQ",L"PostEQ",L"PreFdr",L"Post Fader"};
    return std::wstring(taps[position/2])+(position%2 ? L" +M" : L"");
}
constexpr int reelRadius=27;
void usbReel(Canvas& c,int x,int y,double phase) {
    const auto& p=c.colors;
    c.ellipse(x-reelRadius,y-reelRadius,2*reelRadius,2*reelRadius,p.tab,p.border);
    c.ellipse(x-12,y-12,24,24,p.well,p.border);
    constexpr int spokes=6;
    for (int spoke=0;spoke<spokes;++spoke) {
        const auto angle=phase+spoke*math::tau<double>/spokes;
        c.line(x+14*std::cos(angle),y+14*std::sin(angle),
               x+22*std::cos(angle),y+22*std::sin(angle),p.paper,3);
    }
}
}

void Rack::drawUsb413(lcd::Canvas& c,const x32::Mixer& m,const wchar_t* elapsed) const {
    using namespace lcd;
    const auto& p=c.colors;
    Encoders keys{};
    if (!tab) {
        for (int side=0;side<2;++side) {
            const int y=91+side*28;
            c.text(side ? L"RIGHT" : L"LEFT",5,y,50,24,type413::caption,p.paper);
            c.box(57,y,127,24,p.well);
            c.text(usbSignalName(m.usbRecordRoutes[side].signal),60,y,121,24,type413::label,p.paper,true);
        }
        meterPair413(c,5,158,88,232,L"RECORD",meters.usbRecord);
        meterPair413(c,96,158,88,232,L"PLAYBACK",meters.usbPlay);
        c.panel(193,91,303,300,p.well);
        c.panel(206,107,277,157,p.tab);
        c.box(218,119,253,32,p.choiceField);
        c.text(recordName,223,119,243,32,type413::label,p.ink);
        c.panel(222,161,246,83,p.background);
        constexpr int leftHub=273, rightHub=415, hubY=201;
        constexpr int tapeY=hubY+reelRadius;
        c.line(leftHub,tapeY,rightHub,tapeY,p.border,1.5f);
        const auto phase=recordSeconds*math::tau<double>/8;
        usbReel(c,leftHub,hubY,phase);
        usbReel(c,rightHub,hubY,phase);
        const wchar_t* status=usbRecording ? L"REC" : usbPaused ? L"PAUSE" : usbPlaying ? L"PLAY" : L"STOP";
        c.text(status,207,272,86,42,type413::heading,usbRecording ? p.recordTime : p.amber);
        c.text(elapsed,292,270,188,46,26,p.paper,true);
        const wchar_t* symbols[]={L"■",L"▶",L"◀◀",L"▶▶",L"●"};
        const wchar_t* actions[]={L"STOP",L"PLAY / PAUSE",L"REWIND",L"FAST FORWARD",L"RECORD"};
        for (int i=0;i<5;++i) {
            const int x=205+56*i;
            bool active=i==0 ? !usbPlaying && !usbRecording && !usbPaused :
                        i==1 ? usbPlaying || usbPaused : i==4 && usbRecording;
            c.panel(x,328,52,46,active ? p.selectedTap : p.tab);
            c.text(i==1 && usbPaused ? L"Ⅱ" : symbols[i],x,330,52,42,18,i==4 ? p.recordTime : p.paper,true);
            keys[i].button=actions[i];
            keys[i].lit=active;
        }
        c.heading413(505,86,288,L"NEXT TRACKS");
        c.box(505,113,288,277,p.well);
        constexpr int rows=13, rowHeight=20;
        int firstRow=std::clamp(trackRow-rows/2,0,std::max(0,int(tracks.size())-rows));
        for (int row=firstRow;row<std::min(firstRow+rows,int(tracks.size()));++row) {
            int y=117+(row-firstRow)*rowHeight;
            listRowFrame413(c,509,y,280,rowHeight,row==trackRow,tracks[row]==loadedTrack);
            c.text(trackLabel(tracks[row]),515,y,267,rowHeight,type413::label,p.paper,true);
        }
        if (tracks.empty()) c.text(presetUsb.empty() ? L"No USB drive" : L"No audio files",510,213,277,44,type413::label,p.paper);
        keys[5]={L"Scroll",{},L"PLAY TRACK"};
    } else {
        const auto& route=m.usbRecordRoutes[recordSide];
        const int source=usbSourceChoice.value_or(route.signal);
        const int tap=usbTapChoice.value_or(route.position());
        const auto playFolder=loadedTrack.empty() ? browseDirectory : loadedTrack.parent_path();
        c.text(L"PLAY FOLDER",6,82,123,24,type413::caption,p.paper);
        c.text(L"PUSH TO EDIT",6,108,123,23,type413::caption,p.paper);
        c.box(139,84,654,22,p.well);
        c.text(presetUsb.empty() ? L"No USB drive" : L"/"+playFolder.generic_wstring(),
               143,84,646,22,type413::label,p.paper,true);

        constexpr int bodyTop=151, rowHeight=20, columnWidth=120;
        c.box(5,bodyTop,123,238,p.well);
        c.text(L"REC INPUT",5,bodyTop,123,30,type413::caption,p.paper);
        levelMeter413(c,21,192,87,meters.usbRecord[0]);
        levelMeter413(c,55,192,-1,meters.usbRecord[1]);

        auto heading=[&](int x,int width,const wchar_t* upper,const wchar_t* lower,int labelWidth) {
            if (upper) c.text(upper,x,109,width,18,type413::caption,p.paper);
            bracketHeading413(c,x,125,width,lower,labelWidth);
        };
        heading(140,126,L"RECORD",L"LVL TRIM",60);
        keys[0].button=L"SELECT FOLDER";
        for (int side=0;side<2;++side) {
            const int x=140+side*63;
            Encoder trim{L"Rec. Trim",trimText(m.usbTrimHalfDb[side]),side ? L"RIGHT" : L"LEFT",
                         (m.usbTrimHalfDb[side]+12)/60.f};
            trim.separateUnit();
            if (side==recordSide) {
                c.outline(x,bodyTop,62,99,p.amber);
                keys[1]=trim;
                keys[1].leftChoice=L"LEFT"; keys[1].rightChoice=L"RIGHT";
            }
            value413(c,x+6,bodyTop+5,50,trim.value,L"");
            knob413(c,x+31,bodyTop+54,trim);
            c.text(trim.button,x,bodyTop+76,62,21,type413::caption,p.paper);
        }
        auto column=[&](int x,int count,int focus,int applied,auto label) {
            constexpr int rows=11;
            const int start=std::clamp(focus-rows+1,0,std::max(0,count-rows));
            for (int i=start;i<std::min(count,start+rows);++i) {
                const int y=bodyTop+(i-start)*rowHeight;
                listRowFrame413(c,x,y,columnWidth,rowHeight,i==focus,i==applied);
                c.text(label(i),x+4,y,columnWidth-8,rowHeight,type413::label,p.paper,true);
            }
        };
        constexpr int categoryX=284, sourceX=413, tapX=542, assignedX=671;
        heading(categoryX,columnWidth,nullptr,L"CATEGORY",74);
        heading(sourceX,columnWidth,L"SIGNAL",L"SOURCE",58);
        heading(tapX,columnWidth,nullptr,L"TAP",32);
        heading(assignedX,columnWidth,recordSide ? L"RIGHT" : L"LEFT",L"SOURCE",58);
        const int lastSource=std::max(int(talkOut),route.signal);
        column(categoryX,category(lastSource)+2,category(source)+1,category(route.signal)+1,[](int i){
            if (!i) return L"OFF";
            return first[i-1]==listenL ? L"Monitor/TB" : categories[i-1];
        });
        column(sourceX,lastSource+1,source,route.signal,usbSignalName);
        if (hasTap(source))
            column(tapX,2*int(Tap::postFader)+1,tap,hasTap(route.signal) ? route.position() : -1,usbTapLabel);

        // Only committed assignments supply the summary, icon, strip color and user label.
        auto assignedField=[&](int y,const std::wstring& label) {
            c.box(assignedX,y,columnWidth,rowHeight,p.well);
            c.box(assignedX+1,y+1,columnWidth-2,rowHeight-2,p.face);
            c.text(label,assignedX+2,y,columnWidth-4,rowHeight,type413::label,p.paper);
        };
        assignedField(bodyTop,usbSignalName(route.signal));
        assignedField(bodyTop+rowHeight,hasTap(route.signal) ? usbTapLabel(route.position()) : L"");
        const int iconTop=bodyTop+2*rowHeight;
        c.box(assignedX,iconTop,columnWidth,69,p.background);
        const int strip=outputSignalStrip(route.signal);
        std::wstring stripLabel;
        if (strip>=0) {
            const auto& tag=setup.strips[strip];
            constexpr int lineArrayIcon=65, faderIcon=69;
            const bool mainOutput=strip==stereoStrip || strip==monoStrip;
            const int icon=tag.icon ? tag.icon : (mainOutput ? lineArrayIcon : faderIcon);
            c.stripIcon(icon,Gdiplus::Rect(assignedX+30,iconTop+8,52,52),true);
            c.box(assignedX+columnWidth-11,iconTop+2,9,65,stripColors[tag.color%8]);
            stripLabel=sceneText(tag.name);
        }
        assignedField(iconTop+69,stripLabel);
        c.text(L"PLAYBACK",assignedX,289,columnWidth,20,type413::caption,p.paper);
        c.text(L"MODE",assignedX,307,columnWidth,20,type413::caption,p.paper);
        value413(c,assignedX+33,337,54,m.playbackFolder ? L"Folder" : L"Single",L"");
        for (int i=2;i<=4;++i) {
            if (i==4 && !hasTap(source)) continue;
            keys[i].name=L"Select";
            keys[i].turnIcon=ActionIcon::select;
        }
        keys[3].button=L"ASSIGN";
        if (hasTap(source) && hasTap(route.signal)) keys[4].button=L"SET";
        keys[5].leftChoice=L"SINGLE"; keys[5].rightChoice=L"FOLDER";
        keys[5].button=m.playbackFolder ? L"FOLDER" : L"SINGLE";
    }
    footer413(c,keys);
    if (!tab) {
        const wchar_t* transportIcons[]={L"■",L"▶",L"◀◀",L"▶▶",L"●"};
        for (int i=0;i<5;++i)
            c.text(transportIcons[i],frame413::columnLeft(i),405,frame413::columnWidth(i),49,26,i==4 ? p.recordTime : p.paper,true);
    }
}
