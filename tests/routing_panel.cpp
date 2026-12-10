#include "ui/rack.h"
#include "remote/osc.h"
#include "app/settings.h"
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace {
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void click(Rack& rack, int x, int y, x32::Mixer& mixer) {
    rack.press(x, y, mixer);
    rack.release(x, y, mixer);
}
void routingBuffers413() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    Connections cables;
    Inputs in;
    static constexpr int frames=16;
    static constexpr int sockets[]={xlrOut,auxOut,p16Out,aesOutA,aesOutB,cardOut,cardOut+1};
    static constexpr int outputs=int(std::size(sockets));
    for (int i=0;i<outputs;++i) cables.channel[sockets[i]]=i;
    in.local[0]={.125f};
    in.local[1]={.25f};
    in.card[0]={.5f};
    auto press=[&](int id){click(rack,controls[id].x,controls[id].y,m);};
    auto turn=[&](int id,int steps){rack.turn(controls[id].x,controls[id].y,steps,m);};
    auto assign=[&](int id,int steps){turn(id,steps);press(id);};
    auto page=[&](lcd::RoutingPage target){
        press(routingKey);
        int index=lcd::section(rack.view().profile,routingKey).indexOf(int(target));
        for (int i=0;i<index;++i) press(pageRight);
        require(lcd::routingPage(rack.view().profile,rack.view().tab)==target,"Open requested Routing page");
    };
    auto samples=[&]{
        std::array<float,frames*outputs> block{};
        renderPorts(cables,m,in,0,0,nullptr,block.data(),int(std::size(sockets)),frames);
        std::array<float,outputs> result{};
        for (size_t i=0;i<result.size();++i) result[i]=block[i*frames];
        return result;
    };
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    for (auto target:{lcd::RoutingPage::out,lcd::RoutingPage::aux,lcd::RoutingPage::p16}) {
        page(target);
        assign(enc4,directOut);
        assign(enc5,-8);
    }
    page(lcd::RoutingPage::aesA);assign(enc1,int(Bank::local1)-int(m.digital[4]));
    page(lcd::RoutingPage::aesB);assign(enc1,int(Bank::card1)-int(m.digital[10]));
    page(lcd::RoutingPage::user);assign(enc4,2); // User In 1 = Local 2.
    press(enc1);assign(enc4,169);               // User Out 1 = Out 1.
    press(enc2);assign(enc4,1);                 // User Out 2 = Local 1.
    page(lcd::RoutingPage::card);assign(enc1,int(Bank::userOut1)-int(m.digital[0]));
    page(lcd::RoutingPage::xlr);assign(enc1,int(Bank::userOut1)-int(m.xlrBanks[0]));
    page(lcd::RoutingPage::input);turn(enc1,bankCount);
    require(samples()==std::array<float,7>{.125f,.125f,.125f,.125f,.5f,.125f,.125f},
            "Pending Input bank leaves seven physical outputs unchanged");
    press(enc1);
    require(samples()==std::array<float,7>{.25f,.25f,.25f,.125f,.5f,.25f,.125f},
            "User In and User Out reach XLR, Aux, P16 and Card with separate AES A/B buffers");
    press(enc6);
    require(samples()==std::array<float,7>{.5f,.5f,.5f,.125f,.5f,.5f,.125f},
            "Play changes processed outputs and preserves raw and adjacent outputs");
    press(enc6);
    auto field=[](std::string value) {
        value.resize((value.size()+4)&~size_t(3),0);
        return value;
    };
    bool changed=false;
    auto packet=[&](const std::string& path,int value) {
        auto word=htonl(value);
        return field(path)+field(",i")+std::string(reinterpret_cast<const char*>(&word),sizeof(word));
    };
    auto read=[&](const std::string& path,int value){
        require(oscReply(field(path),m,changed)==packet(path,value),"Read applied LCD routing through OSC");
    };
    read("/config/routing/IN/1-8",bankCount);
    read("/config/routing/PLAY/1-8",int(Bank::card1));
    read("/config/routing/AES50A/1-8",int(Bank::local1));
    read("/config/routing/AES50B/1-8",int(Bank::card1));
    read("/config/routing/OUT/1-4",int(Bank::userOut1));
    read("/config/routing/CARD/1-8",int(Bank::userOut1));
    for (auto path:{"/outputs/main/01/src","/outputs/aux/01/src","/outputs/p16/01/src"}) read(path,directOut);
    read("/config/userrout/in/01",2);
    read("/config/userrout/out/01",169);
    page(lcd::RoutingPage::p16);press(enc6);
    assign(enc2,2);assign(enc3,3);assign(enc4,4);assign(enc5,5);
    read("/outputs/p16/01/iQ/group",2);read("/outputs/p16/01/iQ/speaker",3);
    read("/outputs/p16/01/iQ/eq",4);read("/outputs/p16/01/iQ/model",5);
    Scene scene;
    scene.mix=std::make_shared<SceneMix>(SceneMix{m,rack.consoleSetup().strips});
    auto recalled=importScn(exportScn(scene));
    require(recalled.mix->mixer.iq[0].model==5 && recalled.mix->mixer.iq[0].speaker==3 &&
            recalled.mix->mixer.record.banks!=recalled.mix->mixer.play.banks &&
            recalled.mix->mixer.userIn[0]==2 && recalled.mix->mixer.userOut[0]==169,
            "Scene preserves iQ, independent input patches and both user tables");
    turn(enc5,2);
    auto smallerSpeaker=packet("/outputs/p16/01/iQ/speaker",1);
    require(oscReply(smallerSpeaker,m,changed)==smallerSpeaker,"External iQ speaker change");
    press(enc5);
    read("/outputs/p16/01/iQ/model",5);
    press(enc6);
    page(lcd::RoutingPage::user);turn(enc4,1);
    auto external=packet("/config/userrout/in/01",1);
    require(oscReply(external,m,changed)==external,"OSC changes a slot with an active LCD draft");
    press(enc4);
    require(m.userIn[0]==1 && samples()[0]==.125f,"External assignment survives stale confirmation");
    turn(enc4,1);press(pageLeft);press(pageRight);press(enc4);
    require(m.userIn[0]==1,"Leaving User cancels the draft");
    turn(enc4,1);turn(enc4,-1);press(enc4);
    require(samples()==std::array<float,7>{0,0,0,.125f,.5f,0,.125f},
            "Off removes the previous signal while adjacent and raw outputs remain live");
}

void routingBankEdges(lcd::Profile profile) {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    Inputs in;
    Connections cables;
    // One sample per plane, exactly representable and distinct on each AES50 lane.
    constexpr int aesLanes=aesInB-aesInA;
    std::array<float,2*aesLanes> incoming{};
    for (int i=0;i<int(incoming.size());++i) {
        cables.channel[aesInA+i]=i;
        incoming[i]=float(i+1)/128.f;
    }
    for (int i=0;i<32;++i) in.card[i]={float(i+1)/256.f};
    constexpr int cardOffset=2*aesLanes, xlrOffset=cardOffset+channelCount;
    std::array<float,xlrOffset+8> output{};
    for (int i=0;i<xlrOffset;++i) cables.channel[aesOutA+i]=i;
    for (int i=0;i<8;++i) cables.channel[xlrOut+i]=xlrOffset+i;
    auto press=[&](int id){click(rack,controls[id].x,controls[id].y,m);};
    auto assign=[&](int id,int steps){rack.turn(controls[id].x,controls[id].y,steps,m);press(id);};
    rack.setLcdProfile(profile,m);
    auto open=[&](lcd::RoutingPage target){
        press(routingKey);
        for (int i=lcd::section(profile,routingKey).indexOf(int(target));i>0;--i) press(pageRight);
    };
    auto render=[&]{
        return renderPorts(cables,m,in,0,0,incoming.data(),output.data(),int(output.size()),1);
    };
    for (auto target:{lcd::RoutingPage::aesA,lcd::RoutingPage::aesB,lcd::RoutingPage::card}) {
        open(target);
        bool card=target==lcd::RoutingPage::card;
        int offset=card ? 0 : target==lcd::RoutingPage::aesA ? 4 : 10;
        int source=target==lcd::RoutingPage::aesB ? int(Bank::aesB1) : int(Bank::aesA1);
        for (int i=0;i<(card ? 4 : 6);++i) assign(enc1+i,source+i-int(m.digital[offset+i]));
    }
    open(lcd::RoutingPage::xlr);
    assign(enc1,int(Bank::aesA1)-int(m.xlrBanks[0]));
    assign(enc2,int(Bank::aesB1)-int(m.xlrBanks[1]));
    render();
    for (int i=0;i<cardOffset;++i) require(output[i]==incoming[i],"Independent AES50 output planes across all six banks");
    for (int i=0;i<channelCount;++i) require(output[cardOffset+i]==incoming[i],"Card bank edges and channel order");
    for (int i=0;i<8;++i) require(output[xlrOffset+i]==incoming[(i<4 ? 0 : aesLanes)+i],"XLR bank offset and lane order");
    open(lcd::RoutingPage::input);
    for (int i=0;i<4;++i) assign(enc1+i,int(Bank::aesB1)+i-inputBankCode(m.record.banks[i]));
    assign(enc5,9-m.record.auxRemap);
    auto levels=render().meters;
    for (int i=0;i<channelCount;++i) require(levels.inputs[i]==incoming[aesLanes+i],"Record input edges and adjacent banks");
    for (int i=0;i<6;++i) require(levels.inputs[auxStrip+i]==incoming[aesLanes+i],"Aux In Remap B 1-6");
    press(enc6);
    levels=render().meters;
    for (int i=0;i<channelCount;++i) require(levels.inputs[i]==in.card[i][0],"Play selects separate banks for all 32 channels");
    open(lcd::RoutingPage::user);
    auto before=m.userIn;
    press(utilityKey);press(utilityKey);
    require(m.userIn==before,"Cancel conversion preserves the user input table");
    press(utilityKey);press(enc6);
    levels=render().meters;
    for (int i=0;i<channelCount;++i) {
        require(m.userIn[i]==129+i && levels.inputs[i]==in.card[i][0],"Convert Play through User In without changing audio");
    }
}

void routingDrafts413() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    auto press=[&](int id){click(rack,controls[id].x,controls[id].y,m);};
    auto turn=[&](int id,int steps){rack.turn(controls[id].x,controls[id].y,steps,m);};
    auto model=[&]{
        auto state=std::make_unique<Settings>();
        state->mixer=m;
        return encodeSettings(*state);
    };
    press(routingKey);
    for (int i=0;i<9;++i) {
        const auto page=lcd::routingPage(rack.view().profile,rack.view().tab);
        const int layers=page==lcd::RoutingPage::user || page==lcd::RoutingPage::p16 ? 2 : 1;
        for (int layer=0;layer<layers;++layer) {
            for (int e=0;e<6;++e) {
                const bool blank=(page==lcd::RoutingPage::xlr && e>=2 && e<=4) ||
                                 (page==lcd::RoutingPage::card && e==4) ||
                                 (page==lcd::RoutingPage::user && e>=4) ||
                                 ((page==lcd::RoutingPage::out || page==lcd::RoutingPage::aux ||
                                   (page==lcd::RoutingPage::p16 && !layer)) && e==4) ||
                                 (page==lcd::RoutingPage::aux && e==5);
                if (blank) {
                    auto before=model();
                    turn(enc1+e,1);press(enc1+e);
                    require(model()==before && rack.view().tab==i && rack.view().layer==layer,"Empty encoder is inert");
                }
            }
            if (layers==2 && !layer) press(layerDown);
        }
        press(pageRight);
    }
    press(pageRight);
    require(rack.view().tab==8,"Right boundary of PATCH");
    for (int i=8;i>=0;--i) {
        require(rack.view().tab==i,"Reverse PAGE through PATCH and BLOCK");
        press(pageLeft);
    }
    require(rack.view().tab==0,"Left boundary of BLOCK");
    for (int i=0;i<8;++i) press(pageRight);
    turn(enc1,10);turn(enc2,10);turn(enc4,2);press(enc4);
    require(m.userIn.back()==2 && !m.userIn[30],"Assign last user input");
    press(enc1);turn(enc1,10);turn(enc2,10);turn(enc4,2);press(enc4);
    require(m.userOut.back()==2 && !m.userOut[46],"Independent last user output");
    turn(enc2,-1);turn(enc4,2);press(enc4);
    require(m.userOut[46]==2 && m.userOut[47]==2,"One source feeds adjacent slots");
    press(utilityKey);
    m.userIn[1]=129;
    press(enc6);
    require(m.userIn.back()==2 && m.userIn[1]==129 && m.record.banks[0]==Bank::local1,
            "A newer user patch cancels the prepared conversion");
    press(routingKey);
    require(rack.view().tab==0 && rack.view().layer==0,"ROUTING reopens Input");
}

void captureRouting(const std::filesystem::path& directory) {
    UINT count=0,size=0;
    Gdiplus::GetImageEncodersSize(&count,&size);
    std::vector<BYTE> storage(size);
    auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
    require(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok,"Read PNG codecs");
    auto png=std::find_if(codecs,codecs+count,[](const auto& c){return !wcscmp(c.MimeType,L"image/png");});
    require(png!=codecs+count,"Find PNG codec");
    using namespace rackart;
    using namespace x32;
    for (auto profile:{lcd::Profile::classic,lcd::Profile::v4_13}) {
        Rack rack;
        Mixer mix;
        require(rack.load(),"Load panel assets for routing capture");
        rack.setLcdProfile(profile,mix);
        auto press=[&](ControlId id){click(rack,controls[id].x,controls[id].y,mix);};
        const bool preview=profile==lcd::Profile::v4_13;
        if (preview) {
            mix.playback=true;
            mix.play.auxRemap=15;
            mix.digital[2]=Bank::userIn1;
            mix.digital[3]=Bank::userOut25;
            mix.userIn[0]=161;
            mix.userIn[1]=162;
            for (int j=0;j<16;++j) mix.outputs[p16Patch+j].signal=off;
            for (int j=0;j<8;++j)
                mix.outputs[j].signal=j<4 ? busOut+6+j : j<6 ? off : mainL+j-6;
            mix.outputs[auxPatch].signal=busOut;
            auto& tags=rack.consoleSetup().strips;
            tags[0].name="BD";tags[0].icon=1;tags[0].color=6;
            for (int j:{0,6}) {
                auto& tag=tags[busStrip+j];
                tag.name=j ? "MON7 L" : "MON1 L";
                tag.icon=52; // Ear icon assigned to the monitor buses on the photographed Rack.
                tag.color=j ? 6 : 3;
            }
        }
        auto save=[&](const std::string& name,WORD minute,WORD second){
            Gdiplus::Bitmap image(800,480);
            {
                Gdiplus::Graphics g(&image);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                const SYSTEMTIME clock{2026,12,3,9,21,minute,second,0};
                rack.screen(g,mix,{},clock);
            }
            auto filename=directory/("routing-"+name+(preview ? "-413.png" : "-classic.png"));
            require(image.Save(filename.c_str(),&png->Clsid)==Gdiplus::Ok,"Save routing frame");
        };
        constexpr const char* names[]={"block-input","block-aes-a","block-aes-b","block-card","block-xlr",
                                       "patch-out","patch-aux","patch-p16","patch-user"};
        constexpr WORD seconds[]={2,5,8,11,13,17,22,24,25};
        press(routingKey);
        const auto section=lcd::section(profile,routingKey);
        for (int i=0;i<section.count;++i) {
            require(rack.view().tab==i,"Capture correct routing page");
            const int id=section.tabs[i].id;
            save(names[id],preview ? 46 : 48,preview ? seconds[id] : 30);
            if (preview && lcd::RoutingPage(id)==lcd::RoutingPage::out) {
                press(enc2);press(enc6);
                save("patch-out-invert-delay",46,seconds[id]);
                press(enc2);press(enc6);
            }
            if (preview && lcd::RoutingPage(id)==lcd::RoutingPage::input) save("block-input-214623",45,58);
            if (preview && lcd::RoutingPage(id)==lcd::RoutingPage::p16) {
                press(enc6);save("patch-p16-iq",46,41);press(enc6);
            }
            if (preview && lcd::RoutingPage(id)==lcd::RoutingPage::user) {
                press(enc1);save("patch-user-out",46,45);
            }
            press(pageRight);
        }
    }
}

} // namespace

void routingPanel(const char* directory) {
    routingDrafts413();
    routingBuffers413();
    routingBankEdges(lcd::Profile::classic);
    routingBankEdges(lcd::Profile::v4_13);
    if (directory) captureRouting(directory);
}
