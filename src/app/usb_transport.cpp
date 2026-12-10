#include "usb_transport.h"

UsbTransport::~UsbTransport() {
    try { stop(); } catch (...) {}
}

void UsbTransport::stop() {
    if (player) {
        feeds.setPlayer(nullptr);
        player.reset();
        rack.usbPaused=rack.usbPlaying=false;
        rack.recordSeconds=0;
    }
    if (!recorder) return;
    feeds.setRecorder(nullptr);
    auto finished=std::move(recorder);
    rack.usbRecording=false;
    finished->finish();
    rack.recordSeconds=rack.trackDuration=finished->seconds();
    rack.recordingFinished(finished->path);
}

void UsbTransport::play(const std::filesystem::path& track,unsigned rate) {
    if (track.empty()) return;
    auto next=std::make_unique<UsbPlayer>(rack.presetUsb/track,rate);
    feeds.setPlayer(next.get());
    player=std::move(next);
    rack.loadedTrack=track;
    rack.trackDuration=player->frames/player->rate;
    rack.recordName=track.filename().wstring();
    rack.recordSeconds=0;
    rack.usbPlaying=true;
    rack.usbPaused=false;
}

void UsbTransport::apply(Rack::UsbAction action,const x32::Mixer& mix) {
    using A=Rack::UsbAction;
    if (action==A::stop) { stop(); return; }
    if (rack.presetUsb.empty() || recorder) return;
    if (action==A::record) {
        auto next=std::make_unique<UsbRecorder>(rack.recordFolder(),mix.rate());
        stop();
        rack.recordName=next->path.filename().wstring();
        rack.trackDuration=0;
        rack.recordSeconds=0;
        recorder=std::move(next);
        feeds.setRecorder(recorder.get());
        rack.usbRecording=true;
    } else if (action==A::playSelected) {
        play(rack.selectedPlaybackTrack(),mix.rate());
    } else if (action==A::play) {
        if (!player) play(rack.loadedTrack.empty() ? rack.selectedPlaybackTrack() : rack.loadedTrack,mix.rate());
        else if (rack.view().profile==lcd::Profile::v4_13 || rack.usbPaused) {
            rack.usbPaused=!rack.usbPaused;
            rack.usbPlaying=!rack.usbPaused;
            feeds.setPlayer(rack.usbPlaying ? player.get() : nullptr);
            rack.recordSeconds=player->position()/player->rate;
        }
    } else if (player && (action==A::rewind || action==A::forward)) {
        constexpr int seekSeconds=5;
        feeds.setPlayer(nullptr);
        const auto delta=std::int64_t(seekSeconds)*player->rate;
        auto frame=std::int64_t(player->position())+(action==A::rewind ? -delta : delta);
        try {
            player->seek(std::clamp<std::int64_t>(frame,0,player->frames));
        } catch (...) { stop(); throw; }
        if (!rack.usbPaused) feeds.setPlayer(player.get());
        rack.recordSeconds=player->position()/player->rate;
    }
}

bool UsbTransport::tick(const x32::Mixer& mix) {
    const auto previous=rack.recordSeconds;
    try {
        if (recorder) {
            recorder->check();
            rack.recordSeconds=recorder->seconds();
        }
        if (player && !rack.usbPaused) {
            player->check();
            auto pos=player->position();
            rack.recordSeconds=pos/player->rate;
            if (pos==player->frames) {
                auto next=mix.playbackFolder ? rack.nextPlaybackTrack() : std::filesystem::path{};
                stop();
                play(next,mix.rate());
                if (player && rack.view().profile==lcd::Profile::classic) {
                    auto row=std::find(rack.tracks.begin(),rack.tracks.end(),next);
                    if (row!=rack.tracks.end()) rack.trackRow=int(row-rack.tracks.begin());
                }
                return true;
            }
        }
    } catch (...) { stop(); throw; }
    return previous!=rack.recordSeconds;
}
