#include "ui/rack.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace {
using namespace x32;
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
    tracks.clear();
    if (presetUsb.empty()) { trackRow = 0; return; }
    std::error_code ec;
    for (std::filesystem::directory_iterator it(recordFolder(),ec), end; !ec && it!=end; it.increment(ec)) {
        const auto& file=it->path();
        if (it->is_regular_file(ec) && !_wcsicmp(file.extension().c_str(),L".wav"))
            tracks.push_back(file.filename());
    }
    std::sort(tracks.begin(),tracks.end());
    auto found=std::find(tracks.begin(),tracks.end(),selected);
    trackRow=found==tracks.end() ? 0 : int(found-tracks.begin());
}
void Rack::editUsb(int enc,int steps,bool push,x32::Mixer& m) {
    if (usbFoldersOpen) { editUsbFolders(enc,steps,push); return; }
    if (tab==0) {
        if (!push && enc==5 && !tracks.empty())
            trackRow=std::clamp(trackRow+steps,0,int(tracks.size())-1);
        if (!push) return;
        constexpr UsbAction actions[]={UsbAction::stop,UsbAction::play,UsbAction::rewind,
            UsbAction::forward,UsbAction::record,UsbAction::playSelected};
        if (!usbRecording || enc==0) usbAction=actions[enc];
        return;
    }
    if (enc==5 && push) { m.playbackFolder=!m.playbackFolder; return; }
    if (usbRecording) return;
    auto& route=m.usbRecordRoutes[recordSide];
    int group=category(route.signal);
    if (enc==0 && push && !usbPlaying) openUsbFolders();
    if (enc==1 && push) recordSide=1-recordSide;
    if (push) return;
    if (enc==1) m.usbTrimHalfDb[recordSide]=std::clamp(m.usbTrimHalfDb[recordSide]+steps,-12,48);
    if (enc==2) {
        int next=std::clamp(group+steps,0,5);
        if (next!=group) route.signal=first[next];
    }
    if (enc==3) route.signal=std::clamp(route.signal+steps,first[group],first[group+1]-1);
    if (enc==4 && group<4)
        route.tap=x32::Tap(std::clamp(int(route.tap)+steps,int(x32::Tap::preEq),int(x32::Tap::postFader)));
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
            c.text(tracks[i].wstring(),545,y,236,25,15,i==trackRow ? c.colors.textInk : c.colors.paper,false,true);
        }
        if (tracks.empty()) c.text(presetUsb.empty() ? L"No USB drive" : L"No WAV files",540,208,246,46,16,c.colors.paper);
        const wchar_t* buttons[]={L"Stop",L"Play",L"Rewind",L"Fast Forward",L"Record",L"Play Track"};
        for (int i=0;i<6;++i) knobs[i].button=buttons[i];
        knobs[1].lit=usbPlaying;
        knobs[4].lit=usbRecording;
        knobs[5].name=L"Track";
        if (!tracks.empty()) knobs[5].value=std::to_wstring(trackRow+1);
    } else {
        const auto& route=m.usbRecordRoutes[recordSide];
        int group=category(route.signal);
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
