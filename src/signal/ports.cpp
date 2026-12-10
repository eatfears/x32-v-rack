#include "ports.h"
#include <cmath>
#include <optional>
#include <random>

namespace x32 {
std::wstring socketName(int port) {
    if (port < auxIn) return L"XLR IN " + std::to_wstring(port + 1);
    if (port < rcaIn) return L"AUX IN " + std::to_wstring(port - auxIn + 1);
    if (port < talkback) return L"AUX IN " + std::to_wstring(port - rcaIn + 5) + L" RCA";
    if (port == talkback) return L"TALKBACK";
    if (port < auxOut) return L"XLR OUT " + std::to_wstring(port - xlrOut + 1);
    if (port < rcaOut) return L"AUX OUT " + std::to_wstring(port - auxOut + 1);
    if (port < monitorL) return L"AUX OUT " + std::to_wstring(port - rcaOut + 5) + L" RCA";
    if (port == monitorL) return L"MONITOR L";
    if (port == monitorR) return L"MONITOR R";
    if (port == phones) return L"PHONES";
    constexpr int starts[] = {aesInA, aesInB, cardIn, aesOutA, aesOutB, cardOut, p16Out};
    constexpr const wchar_t* names[] = {L"AES50-A IN ",  L"AES50-B IN ", L"Card IN ", L"AES50-A OUT ",
                                        L"AES50-B OUT ", L"Card OUT ",   L"P16 OUT "};
    for (int i = 6; i >= 0; --i)
        if (port >= starts[i]) return names[i] + std::to_wstring(port - starts[i] + 1);
    return {};
}
int jackPairFirst(int port) {
    // Each bank contains complete odd/even jack pairs, including the RCA 5/6 jacks.
    if (port >= xlrIn && port < talkback) return port - (port - xlrIn) % 2;
    if (port >= xlrOut && port <= monitorR) return port - (port - xlrOut) % 2;
    return -1;
}

bool Connections::canAssignPair(int port, int channelIndex, int deviceChannels) const {
    const int first = jackPairFirst(port);
    if (first < 0 || channelIndex < 0 || deviceChannels < 2 || channelIndex >= deviceChannels - 1) return false;
    return !captureSocket(first) ||
           (available(first, channelIndex, deviceChannels) && available(first + 1, channelIndex + 1, deviceChannels));
}

void Connections::assignPair(int port, int channelIndex, int deviceChannels) {
    if (!canAssignPair(port, channelIndex, deviceChannels)) return;
    const int first = jackPairFirst(port);
    assign(first, channelIndex);
    assign(first + 1, channelIndex + 1);
}

static bool overlapsOutput(const Connections& cables, int other, int first, int width) {
    return !captureSocket(other) && cables.channel[other] >= 0 &&
           first < cables.channel[other] + socketWidth(other) &&
           cables.channel[other] < first + width;
}
void Connections::assign(int port, int firstChannel) {
    if (port < 0 || port >= socketCount) return;
    if (port < phones && channel[port] < 0 && firstChannel >= 0) {
        static thread_local std::mt19937 generator{std::random_device{}()};
        std::uniform_int_distribution<int> finish(0, int(PlugFinish::metal));
        rearFinish[port] = PlugFinish(finish(generator));
    }
    if (!captureSocket(port) && firstChannel >= 0) {
        for (int p = xlrOut; p < socketCount; ++p)
            if (p != port && overlapsOutput(*this, p, firstChannel, socketWidth(port))) channel[p] = -1;
    }
    channel[port] = firstChannel;
}
void Connections::unplug(int port) {
    if (port < 0 || port >= socketCount) return;
    if (port == aesInA || port == aesInB || port == cardIn) {
        const int width = port == cardIn ? 32 : 48;
        std::fill_n(channel.begin() + port, width, -1);
        std::fill_n(channel.begin() + port + (aesOutA - aesInA), width, -1);
    } else if (port == p16Out) {
        std::fill_n(channel.begin() + port, 16, -1);
    } else channel[port] = -1;
}
bool Connections::used(bool capture) const {
    for (int p = 0; p < socketCount; ++p)
        if (captureSocket(p) == capture && channel[p] >= 0) return true;
    return false;
}
bool Connections::available(int port, int first, int count) const {
    if (first < 0 || first + socketWidth(port) > count) return false;
    if (captureSocket(port)) {
        // TRS and RCA 5/6 are alternate jacks for the same input.
        if (port >= auxIn + 4 && port < talkback) return channel[port < rcaIn ? port + 2 : port - 2] < 0;
        return true;
    }
    return !outputInUse(first, socketWidth(port), port);
}
bool Connections::outputInUse(int first, int width, int exceptPort) const {
    for (int p = xlrOut; p < socketCount; ++p)
        if (p != exceptPort && overlapsOutput(*this, p, first, width)) return true;
    return false;
}
namespace {
int captureSource(int port) {
    if (port < auxIn) return port;
    if (port < rcaIn) return auxSource + port - auxIn;
    if (port < talkback) return auxSource + 4 + port - rcaIn;
    if (port == talkback) return talkSource;
    if (port < aesInB) return aesA + port - aesInA;
    if (port < cardIn) return aesB + port - aesInB;
    return cardSource + port - cardIn;
}
float peak(const float* plane, unsigned n, float previous = 0) {
    if (plane)
        for (unsigned j = 0; j < n; ++j)
            previous = std::max(previous, std::abs(plane[j]));
    return previous;
}
struct PortSignals {
    const Mixer& mix;
    const Inputs& sources;
    const LiveInputs& live;
    const AudioBlock& block;
    std::size_t position;
    unsigned frames;

    const float* raw(int id, Plane& clip) const {
        if (mix.availableSource(id) != id) return nullptr;
        const float* samples = live[id];
        if (!samples) {
            const auto& file = sources.sourceClip(id);
            if (file.empty()) return nullptr;
            file.readLoop(position, mix.rate(), clip.data(), frames);
            samples = clip.data();
        }
        if (id >= localCount || !mix.headAmp[id]) return samples;
        float gain = std::pow(10.f, mix.headAmp[id] / 200.f);
        for (unsigned j = 0; j < frames; ++j) clip[j] = samples[j] * gain;
        return clip.data();
    }

    const float* fromBank(Bank bank, int lane, Plane& clip) const {
        int code = mix.bankSource(bank, lane);
        if (code <= 168) return raw(Mixer::rawSource(code), clip);
        if (code >= 207) return (code == 207 ? block.monitorLeft : block.monitorRight).data();
        return block.patched[outputPatchIndex(code)].data();
    }

    const float* output(int port, Plane& clip) const {
        if (port < auxOut) return fromBank(mix.xlrBanks[(port - xlrOut) / 4], (port - xlrOut) % 8, clip);
        if (port < rcaOut) return block.patched[auxPatch + port - auxOut].data();
        if (port < monitorL) return block.patched[auxPatch + 4 + port - rcaOut].data();
        if (port <= phones) return (port == monitorR ? block.speakerRight : block.speakerLeft).data();
        if (port >= p16Out) return block.patched[p16Patch + port - p16Out].data();
        if (port >= cardOut + Mixer::usbChannels[mix.cardMode][0]) return nullptr;
        int lane = port >= cardOut ? port - cardOut : 32 + port - aesOutA;
        return fromBank(mix.digital[lane / 8], lane % 8, clip);
    }
};
} // namespace
void PortTransition::start(const Mixer& current, const Mixer& next, ProcessingHistory& state) {
    previous = current;
    const unsigned duration = current.rate() / 200;
    state.startTransition(current, next, history, duration);
    remaining = duration;
}
void LiveMix::reset(const Mixer& mixer) {
    active = mixer;
    pending.reset();
}
void LiveMix::update(const Mixer& mixer) {
    if (pending && pending->sameAudioSettings(mixer)) return;
    if (active.sameAudioSettings(mixer)) pending.reset();
    else pending = mixer;
}
void LiveMix::apply(PortTransition* transition, ProcessingHistory& history) {
    if (!pending || (transition && transition->remaining)) return;
    if (transition) transition->start(active, *pending, history);
    active = *pending;
    pending.reset();
}
PortLevels renderPorts(const Connections& cables, const Mixer& mix, const Inputs& sources,
                       int selectedChannel, std::size_t position, const float* input, float* output,
                       unsigned outputChannels, unsigned frames, Stereo* main, ProcessingHistory* history,
                       PortTransition* transition, Analyzer* analyzer, RtaTap tap,
                       Analyzer* remoteAnalyzer, RtaTap remoteTap, UsbRecordFeed* recorder, UsbPlaybackFeed* player,
                       CardPort* card) {
    std::optional<ProcessingHistory> isolated;
    if (!history) history = &isolated.emplace();
    if (output) std::fill_n(output, std::size_t(outputChannels) * frames, 0.f);
    PortLevels levels{};
    AudioBlock block;
    if (analyzer && tap.strip < 0) {
        analyzer->stop();
        analyzer = nullptr;
    }
    Analyzer* remoteSource = remoteAnalyzer;
    if (remoteAnalyzer && (remoteTap.strip < 0 || (analyzer && tap == remoteTap))) {
        remoteAnalyzer->stop();
        remoteSource = remoteTap.strip < 0 ? nullptr : analyzer;
        remoteAnalyzer = nullptr;
    }
    float analogVolume = mix.monitorLevel.gain();
    float oldVolume = transition && transition->remaining ? transition->previous.monitorLevel.gain() : 0.f;
    std::array<float,2> trim;
    for (int side = 0; side < 2; ++side) trim[side] = std::pow(10.f, mix.usbTrimHalfDb[side] / 40.f);
    for (unsigned offset = 0; offset < frames; offset += blockSize) {
        unsigned n = std::min(frames - offset, blockSize);
        LiveInputs live{};
        CardPlanes cardPlayback, cardRecord;
        bool usbConnected = card && card->receive(cardPlayback, n);
        for (int p = 0; input && p < aesOutA; ++p) {
            if (usbConnected && p >= cardIn) continue;
            if (!captureSocket(p) || cables.channel[p] < 0) continue;
            const float* src = input + std::size_t(cables.channel[p]) * frames + offset;
            live[captureSource(p)] = src;
            levels.sockets[p] = peak(src, n, levels.sockets[p]);
        }
        if (usbConnected) for (int ch = 0; ch < channelCount; ++ch) {
            live[cardSource + ch] = cardPlayback[ch].data();
            levels.sockets[cardIn + ch] = peak(live[cardSource + ch], n, levels.sockets[cardIn + ch]);
        }
        auto meterFile = [&](int source, int port, const Clip& file) {
            if (live[source] || file.empty()) return;
            Plane samples;
            file.readLoop(position + offset, mix.rate(), samples.data(), n);
            levels.sockets[port] = peak(samples.data(), n, levels.sockets[port]);
        };
        for (int ch = 0; ch < localCount; ++ch)
            meterFile(ch, xlrIn + ch, sources.local[ch]);
        if (!usbConnected)
            for (int ch = 0; ch < Mixer::usbChannels[mix.cardMode][1]; ++ch)
                meterFile(cardSource + ch, cardIn + ch, sources.card[ch]);
        std::array<Plane,2> playback;
        if (player) {
            player->read(playback[0], playback[1], n);
            for (int side = 0; side < 2; ++side) {
                live[usbSource + side] = playback[side].data();
                auto& level = levels.meters.usbPlay[side];
                level = peak(live[usbSource + side], n, level);
            }
        }
        sources.process(mix, position + offset, block, n, live, history,tap.effectSide());
        if (analyzer) analyzer->feed(tap,block,n,position + offset, mix.rate());
        if (remoteAnalyzer) remoteAnalyzer->feed(remoteTap,block,n,position + offset,mix.rate());
        PortSignals signals{mix, sources, live, block, position + offset, n};
        unsigned fade = transition ? std::min(n, transition->remaining) : 0;
        Plane oldWeight;
        if (fade) {
            sources.process(transition->previous, position + offset, transition->block, fade,
                            live, &transition->history);
            for (unsigned j = 0; j < fade; ++j) {
                float t = float(transition->remaining - j - 1) / (mix.rate() / 200 - 1);
                oldWeight[j] = t * t * (3.f - 2.f * t);
            }
            transition->remaining -= fade;
        }
        auto& m = levels.meters;
        for (int i=0;i<Automix::inputs;++i)
            m.automixReduction[i]=std::max(m.automixReduction[i],block.automixReduction[i]);
        for (int i = 0; i < dcaStrip; ++i) {
            m.reduction[i].gate=std::max(m.reduction[i].gate,block.reduction[i].gate);
            m.reduction[i].compressor=std::max(m.reduction[i].compressor,block.reduction[i].compressor);
            m.strips[i] = peak(block.pre[i].data(), n, m.strips[i]);
            m.post[i] = peak(block.post[i].data(), n, m.post[i]);
            for (int k = 0; k < sendCount(i); ++k)
                m.sends[i][k] = std::max(m.sends[i][k], block.sendPeaks[i][k]);
        }
        for (int i = 0; i < patchCount; ++i)
            m.outputs[i] = peak(block.patched[i].data(), n, m.outputs[i]);
        for (int slot=0;slot<int(m.fxPhase.size());++slot) {
            m.fxPhase[slot].leftEnergy+=block.fxPhase[slot].leftEnergy;
            m.fxPhase[slot].rightEnergy+=block.fxPhase[slot].rightEnergy;
            m.fxPhase[slot].cross+=block.fxPhase[slot].cross;
        }
        for (int side=0;side<16;++side) {
            m.fxGainReduction[side]=std::max(m.fxGainReduction[side],block.fxGainReduction[side]);
            for (int k=0;k<5;++k) m.fxBands[side][k]=std::max(m.fxBands[side][k],block.fxBands[side][k]);
            m.fxInputs[side] = peak(block.fxInputs[side].data(),n,m.fxInputs[side]);
            m.fxOutputs[side] = side<8 && mix.fxFeed[side] ? peak(block.pre[fxStrip+side].data(),n,m.fxOutputs[side]) :
                std::max(m.fxOutputs[side],block.fxInsertOutputPeaks[side]);
        }
        Plane clip;
        for (int i = 0; i < fxStrip; ++i) {
            int id = mix.slotInput(i + 1);
            m.inputs[i] = peak(signals.raw(id, clip), n, m.inputs[i]);
        }
        m.post[stereoStrip] = peak(block.left.data(), n, peak(block.right.data(), n, m.post[stereoStrip]));
        m.oscillator = std::max(m.oscillator, block.oscillatorPeak);
        m.talkLevel = std::max(m.talkLevel, block.talkPeak);
        m.talkReduction = std::max(m.talkReduction, block.talkReduction);
        m.mono = peak(block.post[monoStrip].data(), n, m.mono);
        m.monitor.left = peak(block.monitorLeft.data(), n, m.monitor.left);
        m.monitor.right = peak(block.monitorRight.data(), n, m.monitor.right);
        levels.main.left = peak(block.left.data(), n, levels.main.left);
        levels.main.right = peak(block.right.data(), n, levels.main.right);
        // Blend at the signal boundary, before any device or recorder consumes it.
        auto blend = [&](float* dst, const float* current, const float* before,
                         float gain = 1.f, float oldGain = 1.f) {
            for (unsigned j = 0; j < n; ++j) {
                float value = current ? current[j] * gain : 0.f;
                if (j < fade) {
                    const float old = before ? before[j] * oldGain : 0.f;
                    value += oldWeight[j] * (old - value);
                }
                dst[j] = value;
            }
        };
        auto recording = [&](const Mixer& settings, const AudioBlock& audio, int side,
                             const PortSignals& ports, Plane& temporary) {
            if (settings.usbRecordRoutes[side].signal == usbCardOut1)
                return ports.output(cardOut, temporary);
            return audio.usbRecord[side].data();
        };
        for (int side = 0; side < 2; ++side) {
            Plane currentClip, oldClip, recorded;
            auto current = recording(mix, block, side, signals, currentClip);
            const float* old = nullptr;
            float oldTrim = 1.f;
            if (fade) {
                const auto& previous = transition->previous;
                PortSignals ports{previous, sources, live, transition->block, position + offset, fade};
                old = recording(previous, transition->block, side, ports, oldClip);
                oldTrim = std::pow(10.f, previous.usbTrimHalfDb[side] / 40.f);
            }
            blend(recorded.data(), current, old, trim[side], oldTrim);
            block.usbRecord[side] = recorded;
            m.usbRecord[side] = peak(recorded.data(), n, m.usbRecord[side]);
        }
        if (recorder) recorder->append(block.usbRecord[0].data(), block.usbRecord[1].data(), n);
        if (main) {
            Plane left, right;
            blend(left.data(), block.left.data(), fade ? transition->block.left.data() : nullptr);
            blend(right.data(), block.right.data(), fade ? transition->block.right.data() : nullptr);
            for (unsigned j = 0; j < n; ++j) main[offset + j] = {left[j], right[j]};
        }
        for (int p = xlrOut; p < socketCount; ++p) {
            if (captureSocket(p)) continue;
            const float* src = signals.output(p, clip);
            float gain = p >= monitorL && p <= phones ? analogVolume : 1.f;
            Plane oldClip, rendered;
            const float* old = nullptr;
            if (fade) {
                PortSignals previous{transition->previous, sources, live, transition->block, position + offset, fade};
                old = previous.output(p, oldClip);
            }
            const float oldGain = p >= monitorL && p <= phones ? oldVolume : 1.f;
            blend(rendered.data(), src, old, gain, oldGain);
            levels.sockets[p] = std::max(levels.sockets[p], peak(rendered.data(), n));
            if (usbConnected && p >= cardOut && p < p16Out) {
                cardRecord[p - cardOut] = rendered;
                continue;
            }
            int ch = cables.channel[p];
            auto write = [&](const Plane& plane, int channel) {
                if (!output || ch < 0 || unsigned(ch + socketWidth(p)) > outputChannels) return;
                float* dst = output + std::size_t(channel) * frames + offset;
                for (unsigned j = 0; j < n; ++j) dst[j] = std::clamp(plane[j], -1.f, 1.f);
            };
            write(rendered, ch);
            if (p == phones) {
                blend(rendered.data(), block.speakerRight.data(),
                      fade ? transition->block.speakerRight.data() : nullptr, gain, oldGain);
                levels.sockets[p] = std::max(levels.sockets[p], peak(rendered.data(), n));
                write(rendered, ch + 1);
            }
        }
        if (usbConnected) card->send(cardRecord, n);
    }
    if (remoteSource) {
        levels.meters.rta = remoteSource->spectrum().latest();
        levels.meters.rtaTap = remoteTap;
    }
    levels.selected = selectedChannel >= 0 && selectedChannel < dcaStrip ? levels.meters.strips[selectedChannel] : 0;
    return levels;
}
} // namespace x32
