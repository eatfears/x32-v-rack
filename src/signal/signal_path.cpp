#include "signal_path.h"
#include "effects/effect_signal.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace x32 {
std::size_t Clip::framesAt(unsigned outputRate) const noexcept {
    return (size() * std::uint64_t(outputRate) + rate / 2) / rate;
}
void Clip::readLoop(std::size_t position, unsigned outputRate, float* output, unsigned count) const {
    if (empty()) {
        std::fill_n(output, count, 0.f);
        return;
    }
    if (rate == outputRate) {
        auto at = position % size();
        for (unsigned j = 0; j < count; ++j) {
            output[j] = (*this)[at];
            if (++at == size()) at = 0;
        }
        return;
    }
    const auto phase = std::uint64_t(position) * rate;
    auto at = (phase / outputRate) % size();
    unsigned fraction = unsigned(phase % outputRate);
    for (unsigned j = 0; j < count; ++j) {
        auto next = at + 1 == size() ? 0 : at + 1;
        output[j] = (*this)[at] + ((*this)[next] - (*this)[at]) * (float(fraction) / outputRate);
        fraction += rate;
        while (fraction >= outputRate) {
            fraction -= outputRate;
            if (++at == size()) at = 0;
        }
    }
}

const Clip& Inputs::sourceClip(int source) const noexcept {
    static const Clip empty;
    if (source < localCount) return local[source];
    if (source >= cardSource && source < auxSource) return card[source - cardSource];
    if (source >= usbSource && source < fxSource) return usb[source - usbSource];
    if (source >= fxSource && source < talkSource) return fxReturns[(source - fxSource) / 2][source % 2];
    return empty;
}
const Clip& Inputs::clip(const Mixer& mixer, int channel) const noexcept {
    return sourceClip(mixer.input(channel));
}
namespace {
template <class Visit> void visitMix(const Mixer& m, Visit visit) {
    // When a bus feeds a channel source, compute that bus first.
    std::array<unsigned, 16> deps{}, blocked{};
    std::array<int, busStrip> feeds{};
    bool returns = false;
    for (int id = 0; id < busStrip; ++id) {
        int source = m.input(id);
        int bus = source >= busSource && source < silentSource ? source - busSource : -1;
        feeds[id] = bus;
        if (bus < 0) continue;
        returns = true;
        const auto& ch = m.channel(id);
        for (int dst = 0; dst < 16; ++dst)
            if (m.send(id, dst).level.on &&
                (m.send(id, dst).level.fader.step() || ch.taps[dst / 2] == Tap::subgroup))
                deps[dst] |= 1u << bus;
    }
    if (returns) {
        auto reach = deps;
        for (int k = 0; k < 16; ++k)
            for (int b = 0; b < 16; ++b)
                if (reach[b] & (1u << k)) reach[b] |= reach[k];
        // Hardware feedback timing is unmeasured. Cyclic sends are stubbed.
        for (int b = 0; b < 16; ++b)
            for (int src = 0; src < 16; ++src)
                if ((deps[b] & (1u << src)) && (reach[src] & (1u << b))) {
                    blocked[src] |= 1u << b;
                    deps[b] &= ~(1u << src);
                }
    }
    for (int id = 0; id < busStrip; ++id)
        if (feeds[id] < 0) visit(id, -1, 0);
    unsigned done = 0;
    while (done != 0xffffu) {
        for (int bus = 0; bus < 16; ++bus) {
            unsigned bit = 1u << bus;
            if ((done & bit) || (deps[bus] & ~done)) continue;
            visit(busStrip + bus, -1, 0);
            done |= bit;
            if (returns)
                for (int id = 0; id < busStrip; ++id)
                    if (feeds[id] == bus) {
                        visit(id, busStrip + bus, blocked[bus]);
                    }
        }
    }
}

struct SoloState {
    unsigned groups = 0;
    int highest = 0;
    int priority(const Mixer& m, int id) const {
        if (m.channel(id).solo) return id < busStrip ? 4 : id < stereoStrip ? 2 : 1;
        return m.channel(id).dcaMask & groups ? 3 : 0;
    }
    explicit SoloState(const Mixer& m) {
        for (int i = 0; i < 8; ++i)
            if (m.channels[dcaStrip + i].solo) groups |= 1u << i;
        for (int id = 0; id < dcaStrip; ++id)
            highest = std::max(highest, priority(m, id));
    }
};
void accumulate(Plane& dst, const Plane& src, float gain, unsigned n) {
    if (gain)
        for (unsigned i = 0; i < n; ++i)
            dst[i] += src[i] * gain;
}
} // namespace
std::size_t Inputs::outputLength(const Mixer& m, int signal) const noexcept {
    std::array<std::size_t, dcaStrip> length{};
    std::array<std::size_t,8> fxLength{};
    auto route = [&](int id, int feed, unsigned blocked) {
        if (id < busStrip) {
            int src=m.input(id);
            length[id]=feed>=0 ? length[feed] : clip(m,id).framesAt(m.rate());
            if (!length[id] && src>=fxSource && src<talkSource) length[id]=fxLength[src-fxSource];
        }
        const auto& ch = m.channel(id);
        auto sendTo = [&](int dst) { length[dst] = std::max(length[dst], length[id]); };
        if (id < matrixStrip) {
            if (ch.mainLR) sendTo(stereoStrip);
            if (ch.mono) sendTo(monoStrip);
        }
        for (int k = 0; k < sendCount(id); ++k) {
            auto& send = m.send(id, k).level;
            if (!(blocked & (1u << k)) && send.on && (send.fader.step() || ch.taps[k / 2] == Tap::subgroup))
                sendTo((id < busStrip ? busStrip : matrixStrip) + k);
        }
    };
    visitMix(m, route);
    for (int i=0;i<8;++i)
        if (m.fxFeed[i]) fxLength[i]=length[m.fxFeed[i]==17 ? monoStrip : busStrip+m.fxFeed[i]-1];
    if (std::any_of(fxLength.begin(),fxLength.end(),[](auto n){return n!=0;})) visitMix(m,route);
    route(stereoStrip, -1, 0);
    route(monoStrip, -1, 0);
    if (signal == listenL || signal == listenR) {
        if (m.keySoloStrip >= 0) {
            const auto& p = m.channel(m.keySoloStrip).processing;
            int source = (m.keySoloGate ? p.gateKey : p.dynKey).source;
            return length[source ? source-1 : m.keySoloStrip];
        }
        SoloState solo(m);
        if (solo.highest || solo.groups) {
            std::size_t longest = 0;
            for (int id = 0; id < dcaStrip; ++id)
                if (solo.highest && solo.priority(m, id) == solo.highest)
                    longest = std::max(longest, length[id]);
            return longest;
        }
        if (!m.monitorSource) return 0;
        if (m.monitorSource >= 5)
            return length[auxStrip + (m.monitorSource == 5 ? 4 : 6) + (signal == listenR)];
        if (m.monitorSource == 2) return std::max(length[stereoStrip], length[monoStrip]);
        return length[stereoStrip];
    }
    if (signal == mainL || signal == mainR) return length[stereoStrip];
    if (signal == mainMono) return length[monoStrip];
    if (signal >= busOut && signal < directOut) return length[busStrip + signal - busOut];
    if (signal >= directOut && signal < listenL) return length[signal - directOut];
    return 0;
}
std::size_t Inputs::mixLength(const Mixer &m) const noexcept {
    return outputLength(m, mainL);
}

void ProcessingHistory::setRate(unsigned newRate) {
    if (rate == newRate) return;
    rate = newRate;
    reset();
    for (auto& strip : stripCoefficients)
        for (auto& band : strip.eq) band.settings.frequency = -1;
}
void ProcessingHistory::reset() {
    oscillatorPhase = 0;
    noiseState = 1;
    pink = {};
    talkEnvelope = 0;
    micEnvelope = {};
    strips = {};
    keys = {};
    keyCursor = 0;
    lines = {};
    memory.resize(lines.size() * maxDelay);
    effectLines={};
    std::fill(rackState.begin(),rackState.end(),FxState{});
    priorEffectMemory=nullptr;
    rackMemory.resize(8*fxdsp::laneSize);
    for (auto& g:graphic) g={};
    effectMemory.resize(8*effectDelaySize);
}
void ProcessingHistory::startTransition(const Mixer& previous, const Mixer& next,
                                        ProcessingHistory& tail, unsigned frames) {
    tail.setRate(rate);
    copyEffectHistory(previous,next,tail,frames);
    tail.oscillatorPhase = oscillatorPhase;
    tail.noiseState = noiseState;
    tail.pink = pink;
    tail.talkEnvelope = talkEnvelope;
    tail.micEnvelope = micEnvelope;
    for (int i=0;i<Automix::inputs;++i)
        if (!next.automix.active(i) || previous.automix.group[i]!=next.automix.group[i]) micEnvelope[i]=0;
    tail.strips = strips;
    tail.keys = keys;
    tail.keyCursor = keyCursor;
    tail.lines = lines;
    tail.memory.resize(lines.size() * maxDelay);
    // The old branch needs only the samples it can read during the transition.
    for (int id = 0; id < int(lines.size()); ++id) {
        if (!lines[id].valid) continue;
        int delay = 0;
        if (id < channelCount) {
            const auto& p = previous.channel(id).processing;
            if (p.delay) delay = p.delaySamples(rate);
        } else if (id < channelCount + auxPatch) delay = previous.outputDelays[id - channelCount].samples(rate);
        else delay = previous.monitorDelay.samples(rate);
        if (!delay) continue;
        int start = (lines[id].cursor + maxDelay - delay) % maxDelay;
        int count = std::min(int(frames), delay);
        int first = std::min(count, maxDelay - start);
        auto base = id * maxDelay;
        std::copy_n(memory.data() + base + start, first, tail.memory.data() + base + start);
        std::copy_n(memory.data() + base, count - first, tail.memory.data() + base);
    }
    // Transposed biquad state depends on its coefficients.
    auto keyChanged = [](const Detector& a, const Detector& b) {
        return a.filter != b.filter || a.filterType != b.filterType || a.frequency != b.frequency;
    };
    for (int id = 0; id <= dcaStrip; ++id) {
        int channel = id == dcaStrip ? stereoStrip : id;
        const auto& a = previous.channel(channel).processing;
        const auto& b = next.channel(channel).processing;
        auto& state = strips[id];
        if (a.lowCutStep != b.lowCutStep) state.hp1 = state.hp2 = 0;
        if (keyChanged(a.gateKey, b.gateKey)) state.gate.filter = {};
        if (keyChanged(a.dynKey, b.dynKey)) state.dyn.filter = {};
        for (int k = 0; k < int(b.bands.size()); ++k) {
            const auto& oldBand = a.bands[k];
            const auto& newBand = b.bands[k];
            if (!(oldBand == newBand))
                state.eq[k] = {};
        }
    }
}

void ProcessingHistory::automixGains(const Mixer& m,AudioBlock& b,const std::array<bool,matrixStrip>& ready,
                                    std::array<Plane,Automix::inputs>& gains,unsigned frames) {
    // Relative microphone envelopes share unity gain within each enabled group.
    // The detector time and the pre-fader insertion point await hardware measurement.
    if (!m.automix.enabled[0] && !m.automix.enabled[1]) {
        micEnvelope = {};
        return;
    }
    constexpr float detectorSeconds=0.020f, silence=1e-8f;
    const float follow=-std::expm1(-1.f/(rate*detectorSeconds));
    std::array<Plane,Automix::groups> sums{};
    for (int ch=0;ch<Automix::inputs;++ch) {
        if (!m.automix.active(ch)) { micEnvelope[ch]=0; continue; }
        const float weight=std::pow(10.f,m.automix.weight[ch]/40.f);
        const auto& channel=m.channel(ch);
        bool audible=m.level(ch).on && !(channel.processing.muteMask & m.mutedGroups);
        for (int i=0;channel.dcaMask && i<8;++i)
            if (channel.dcaMask & (1u<<i)) audible &= m.level(dcaStrip+i).on;
        auto& sum=sums[m.automix.group[ch]-1];
        for (unsigned j=0;j<frames;++j) {
            const float sample=ready[ch] ? b.pre[ch][j] : keys[ch][(keyCursor+j)%blockSize];
            auto& envelope=micEnvelope[ch];
            envelope+=follow*(std::abs(sample)-envelope);
            if (envelope<silence) envelope=0;
            gains[ch][j]=audible ? weight*envelope : 0;
            sum[j]+=gains[ch][j];
        }
    }
    for (int ch=0;ch<Automix::inputs;++ch) {
        if (!m.automix.active(ch)) continue;
        const auto& sum=sums[m.automix.group[ch]-1];
        float minGain=1;
        for (unsigned j=0;j<frames;++j) {
            auto& gain=gains[ch][j];
            gain=sum[j]>silence ? gain/sum[j] : 1.f;
            minGain=std::min(minGain,gain);
        }
        b.automixReduction[ch]=-20.f*std::log10(std::max(silence,minGain));
    }
}

void Inputs::process(const Mixer& m, std::size_t pos, AudioBlock& b, unsigned n,
                     const LiveInputs& live, ProcessingHistory* history,int geqSide) const {
    std::optional<ProcessingHistory> isolated;
    if (!history) history = &isolated.emplace();
    history->setRate(m.rate());
    b = {};
    std::array<Plane,16> fxWet{};
    std::array<Plane,8> fxDry{};
    history->readEffects(m,fxWet,fxDry,n);
    for (int slot=0;slot<int(m.effects.size());++slot) {
        if (m.effects[slot].type!=fxdsp::Edison) continue;
        auto& phase=b.fxPhase[slot];
        for (unsigned j=0;j<n;++j) {
            const float l=fxWet[2*slot][j],r=fxWet[2*slot+1][j];
            phase.leftEnergy+=l*l;
            phase.rightEnergy+=r*r;
            phase.cross+=l*r;
        }
    }
    for (int ch = 0; ch < busStrip; ++ch) {
        int id = m.input(ch);
        if (live[id])
            std::copy_n(live[id], n, b.pre[ch].begin());
        else if (id>=fxSource && id<talkSource &&
                 sourceClip(id).empty() && m.fxFeed[id-fxSource]) {
            int side=id-fxSource;
            float wet=m.effects[side/2].type==fxdsp::StereoDelay ? m.effects[side/2].delay.mix : 1.f;
            for (unsigned j=0;j<n;++j) b.pre[ch][j]=wet*fxWet[side][j]+(1-wet)*fxDry[side][j];
        } else {
            const auto& samples = sourceClip(id);
            if (samples.empty()) continue;
            samples.readLoop(pos, m.rate(), b.pre[ch].data(), n);
        }
    }
    Plane tone{}, talk{};
    if (m.oscillator.enabled) {
        history->generate(m.oscillator, tone, n);
        for (unsigned j = 0; j < n; ++j)
            b.oscillatorPeak = std::max(b.oscillatorPeak, std::abs(tone[j]));
    }
    history->talkSignal(live[talkSource], m.talkLevel.gain(), talk, b, n);
    if ((m.talkActive || m.talkActiveB) && live[talkSource]) {
        for (int path = 0; path < 2; ++path) {
            if (!(path ? m.talkActiveB : m.talkActive)) continue;
            const auto& destinations = path ? m.talkDestB : m.talkDest;
            float gain = m.talkTrim[path].gain();
            for (int d = 0; d < 18; ++d) {
                if (!destinations[d]) continue;
                if (d == 16) {
                    accumulate(b.preLeft, talk, gain, n);
                    accumulate(b.preRight, talk, gain, n);
                } else
                    accumulate(b.pre[d == 17 ? monoStrip : busStrip + d], talk, gain, n);
            }
        }
    }
    Plane keyListen{}, keyRight{};
    std::array<bool,matrixStrip> keyReady{};
    auto prepareInput = [&](int id) {
        const auto& p = m.channel(id).processing;
        float gain = std::pow(10.f, m.gainDb(id)/20.f)*(p.reverse ? -1.f : 1.f);
        if (gain != 1.f)
            for (unsigned j=0;j<n;++j) b.pre[id][j] *= gain;
        if (id < channelCount) history->input(id,p,b.pre[id],n);
        keyReady[id] = true;
    };
    for (int id=0;id<busStrip;++id) {
        int source = m.input(id);
        if (source < busSource || source == silentSource) prepareInput(id);
    }
    std::array<Plane,Automix::inputs> micGains;
    history->automixGains(m,b,keyReady,micGains,n);
    auto dynamic = [&](int id, bool gate, Plane& plane) {
        const auto& p = m.channel(id).processing;
        int source = (gate ? p.gateKey : p.dynKey).source;
        const Plane* external = source && keyReady[source-1] ? &b.pre[source-1] : nullptr;
        bool solo = m.keySoloStrip == id && m.keySoloGate == gate;
        return history->dynamics(id,gate,p,plane,n,solo ? &keyListen : nullptr,external);
    };
    std::array<bool, dcaStrip> unmuted{};
    unmuted[stereoStrip] = m.master.on;
    auto applyInsert = [&](int slot,Plane &audio) {
        if (!slot)
            return;
        int source;
        if (slot >= firstAuxInsertSlot) {
            int aux = slot - firstAuxInsertSlot;
            b.auxInsert[aux] = audio;
            source = auxSource + aux;
        } else {
            int fx=slot-1;
            if (fx<8 && m.fxFeed[fx]) return;
            b.fxInputs[fx]=audio;
            source=fxSource+fx;
            bool internal=fx>=8 || (!live[source] && sourceClip(source).empty());
            if (internal) {
                const auto& effect=m.effects[fx/2];
                if (effect.type>=fxdsp::DualGEQ && effect.type<=fxdsp::TrueEQ) {
                    history->processGraphic(effect,fx,audio,n);
                } else if (fx<8 && effect.type==fxdsp::StereoDelay) {
                    for (unsigned j=0;j<n;++j)
                        audio[j]=fxdsp::blend(audio[j],fxWet[fx][j],effect.delay.mix);
                } else audio=fxWet[fx];
                return;
            }
        }
        if (live[source])
            std::copy_n(live[source], n, audio.begin());
        else {
            const auto &samples = sourceClip(source);
            samples.readLoop(pos, m.rate(), audio.data(), n);
        }
    };
    auto insert = [&](int slot,Plane& audio) {
        applyInsert(slot,audio);
        int side=slot-1;
        if (slot>0 && slot<firstAuxInsertSlot && (side>=int(m.fxFeed.size()) || !m.fxFeed[side])) {
            if (side==geqSide) b.geqOutput=audio;
            auto& peak=b.fxInsertOutputPeaks[side];
            for (unsigned j=0;j<n;++j) peak=std::max(peak,std::abs(audio[j]));
        }
    };
    auto processStrip = [&](int id, unsigned blocked = 0) {
        const auto& ch = m.channel(id);
        const auto& p = ch.processing;
        if (m.oscillator.enabled && id >= busStrip && id != stereoStrip) {
            int destination = id == monoStrip ? oscMainMC : id >= matrixStrip ? oscMatrix + id - matrixStrip : id - busStrip;
            if (m.oscillator.destination == destination) b.pre[id] = tone;
        }
        if (id < busStrip && !keyReady[id]) prepareInput(id);
        if (id >= busStrip && id < matrixStrip) keyReady[id] = true;
        auto processed = b.pre[id];
        if (id < channelCount)
            b.reduction[id].gate = dynamic(id,true,processed);
        if (!p.insertPost)
            insert(p.insertOn ? m.insertSide(id) : 0,processed);
        if ((id < channelCount || id >= busStrip) && !p.dynamicsPost)
            b.reduction[id].compressor = dynamic(id,false,processed);
        b.preEq[id] = processed;
        history->equalize(id, p, processed, n);
        b.postEq[id] = processed;
        if ((id < channelCount || id >= busStrip) && p.dynamicsPost)
            b.reduction[id].compressor = dynamic(id,false,processed);
        if (p.insertPost)
            insert(p.insertOn ? m.insertSide(id) : 0,processed);
        if (id<Automix::inputs && m.automix.active(id))
            for (unsigned j=0;j<n;++j) processed[j]*=micGains[id][j];
        b.preFader[id] = processed;
        bool on = m.level(id).on && !(p.muteMask & m.mutedGroups);
        float gain = m.level(id).fader.gain();
        for (int i = 0; ch.dcaMask && i < 8; ++i) {
            if (!(ch.dcaMask & (1u << i)))
                continue;
            const auto &dca = m.level(dcaStrip + i);
            on = on && dca.on;
            gain *= dca.fader.gain();
        }
        unmuted[id] = on;
        if (!on) return;
        accumulate(b.post[id], processed, gain, n);
        if (id < matrixStrip && (ch.mainLR || ch.mono)) {
            int pan = m.sidePan(id);
            auto lr = panGains(pan);
            float center = ch.mono ? ch.monoLevel.gain() : 0;
            if (m.lcr && ch.mono && ch.mainLR) {
                // Two equal-power curves: L-C and C-R.
                auto arc = panGains(2 * std::abs(pan) - 50);
                center *= arc.left;
                lr = {pan < 0 ? arc.right : 0, pan > 0 ? arc.right : 0};
            }
            if (ch.mainLR) {
                accumulate(b.preLeft, b.post[id], lr.left, n);
                accumulate(b.preRight, b.post[id], lr.right, n);
            }
            if (ch.mono) accumulate(b.pre[monoStrip], b.post[id], center, n);
        }
        for (int i = 0; i < sendCount(id); ++i) {
            const auto& send = m.send(id, i).level;
            if (!send.on || (blocked & (1u << i))) continue;
            auto tap = ch.taps[i / 2];
            float amount = tap == Tap::subgroup ? 1.f : send.fader.gain();
            int dst = (id < busStrip ? busStrip : matrixStrip) + i;
            if (m.linked(dst)) {
                auto lr = panGains(m.effectiveSendPan(id, i));
                amount *= i % 2 ? lr.right : lr.left;
            }
            const auto& source = tap >= Tap::postFader ? b.post[id] : tap == Tap::preFader ? processed :
                                 tap == Tap::postEq ? b.postEq[id] : tap == Tap::preEq ? b.preEq[id] : b.pre[id];
            accumulate(b.pre[dst], source, amount, n);
            if (amount) {
                auto& peak = b.sendPeaks[id][i];
                for (unsigned j = 0; j < n; ++j) peak = std::max(peak, std::abs(source[j] * amount));
            }
        }
    };
    visitMix(m, [&](int id, int feed, unsigned blocked) {
        if (feed >= 0) b.pre[id] = b.post[feed];
        processStrip(id, blocked);
    });
    const auto& master = m.channel(stereoStrip).processing;
    if (m.oscillator.enabled) {
        int dest = m.oscillator.destination;
        if (dest == oscMainL || dest == oscMainLR) b.preLeft = tone;
        if (dest == oscMainR || dest == oscMainLR) b.preRight = tone;
    }
    const Plane inputL=b.preLeft, inputR=b.preRight;
    auto masterDyn = [&] {
        bool solo = m.keySoloStrip == stereoStrip && !m.keySoloGate;
        b.reduction[stereoStrip].compressor = history->dynamics(stereoStrip,false,master,b.preLeft,n,
            solo ? &keyListen : nullptr,nullptr,&b.preRight,solo ? &keyRight : nullptr);
    };
    auto masterInsert=[&] {
        if (!master.insertOn || !master.insert) return;
        int slot=master.insert;
        if (slot<firstAuxInsertSlot) {
            insert(m.insertSide(stereoStrip),b.preLeft);
            insert(m.insertSide(stereoStrip,true),b.preRight);
        } else insert(slot,b.preLeft);
    };
    if (!master.insertPost) masterInsert();
    if (!master.dynamicsPost) masterDyn();
    const Plane preEqL=b.preLeft, preEqR=b.preRight;
    history->equalize(stereoStrip,master,b.preLeft,n);
    history->equalize(dcaStrip,master,b.preRight,n);
    const Plane postEqL=b.preLeft, postEqR=b.preRight;
    b.preEq[stereoStrip] = preEqL;
    b.postEq[stereoStrip] = postEqL;
    b.mainPreEqRight = preEqR;
    b.mainPostEqRight = postEqR;
    if (master.dynamicsPost) masterDyn();
    if (master.insertPost) masterInsert();
    auto mainTap = [&](Tap tap, bool right) -> const Plane& {
        switch (tap) {
        case Tap::input: return right ? inputR : inputL;
        case Tap::preEq: return right ? preEqR : preEqL;
        case Tap::postEq: return right ? postEqR : postEqL;
        case Tap::preFader: return right ? b.preRight : b.preLeft;
        default: return right ? b.right : b.left;
        }
    };
    for (unsigned j=0; j<n; ++j)
        b.pre[stereoStrip][j] = std::max(std::abs(inputL[j]),std::abs(inputR[j]));
    accumulate(b.left, b.preLeft, m.master.gain(), n);
    accumulate(b.right, b.preRight, m.master.gain(), n);
    if (m.master.on) {
        for (int i = 0; i < sendCount(stereoStrip); ++i) {
            const auto& send = m.send(stereoStrip, i);
            float gain = send.level.gain();
            if (!gain) continue;
            auto tap = m.channel(stereoStrip).taps[i / 2];
            const auto& left = mainTap(tap,false);
            const auto& right = mainTap(tap,true);
            auto& dst = b.pre[matrixStrip + i];
            Plane routed{};
            if (m.linked(matrixStrip + i)) {
                float balance = m.effectiveSendPan(stereoStrip, i) / 50.f;
                accumulate(routed, i % 2 ? right : left, gain * std::min(1.f, 1 + (i % 2 ? balance : -balance)), n);
            } else {
                accumulate(routed, left, 0.5f * gain, n);
                accumulate(routed, right, 0.5f * gain, n);
            }
            accumulate(dst,routed,1.f,n);
            auto& peak=b.sendPeaks[stereoStrip][i];
            for (unsigned j=0;j<n;++j) peak=std::max(peak,std::abs(routed[j]));
        }
    }
    processStrip(monoStrip);
    for (int i = matrixStrip; i < stereoStrip; ++i)
        processStrip(i);
    for (int i = 0; i < 8; ++i)
        if (m.fxFeed[i]) b.fxInputs[i] = b.post[m.fxFeed[i]==17 ? monoStrip : busStrip + m.fxFeed[i] - 1];
    if (geqSide>=0 && geqSide<int(m.fxFeed.size()) && m.fxFeed[geqSide])
        b.geqOutput=b.pre[fxStrip+geqSide];
    history->feedEffects(m,b.fxInputs,fxWet,n);
    history->collectEffectMeters(b);
    SoloState solo(m);
    const bool dim = m.monitorDim || (m.talkActive && m.talkDim[0]) || (m.talkActiveB && m.talkDim[1]);
    const float level = m.monitorMute ? 0 : m.monitorGain.gain();
    const float dimLevel = dim || m.dimPfl ? level * std::pow(10.f, m.dimDb / 20.f) : level;
    float monitorGain = dim ? dimLevel : level;
    const float pflGain = m.dimPfl ? dimLevel : monitorGain;
    if (m.keySoloStrip >= 0) {
        accumulate(b.monitorLeft,keyListen,pflGain,n);
        accumulate(b.monitorRight,m.keySoloStrip == stereoStrip ? keyRight : keyListen,pflGain,n);
    } else if (solo.highest || solo.groups) {
        for (int id = 0; id < dcaStrip; ++id) {
            if (!solo.highest || solo.priority(m, id) != solo.highest) continue;
            if (id == stereoStrip) {
                accumulate(b.monitorLeft, b.left, monitorGain, n);
                accumulate(b.monitorRight, b.right, monitorGain, n);
            } else {
                bool afl = m.soloOptions[solo.highest == 3 ? dcaAfl : id < busStrip ? channelAfl : busAfl];
                const auto& plane = afl ? b.post[id] : b.preFader[id];
                Stereo gain = afl ? panGains(m.sidePan(id)) : Stereo{1, 1};
                float soloGain = afl ? monitorGain : pflGain;
                if (afl || !m.linked(id) || !(id % 2)) accumulate(b.monitorLeft, plane, soloGain * gain.left, n);
                if (afl || !m.linked(id) || id % 2) accumulate(b.monitorRight, plane, soloGain * gain.right, n);
            }
        }
    } else {
        if (m.monitorSource == 3) monitorGain = pflGain;
        if (m.sourceTrimHalfDb) monitorGain *= std::pow(10.f, m.sourceTrimHalfDb / 40.f);
        if (m.monitorSource == 5 || m.monitorSource == 6) {
            int aux = m.monitorSource == 5 ? auxStrip + 4 : auxStrip + 6;
            accumulate(b.monitorLeft, b.post[aux], monitorGain, n);
            accumulate(b.monitorRight, b.post[aux + 1], monitorGain, n);
        } else if (m.monitorSource != 0) {
            bool pre = m.monitorSource == 3;
            accumulate(b.monitorLeft, pre ? b.preLeft : b.left, monitorGain, n);
            accumulate(b.monitorRight, pre ? b.preRight : b.right, monitorGain, n);
            if (m.monitorSource == 2) {
                accumulate(b.monitorLeft, b.post[monoStrip], monitorGain, n);
                accumulate(b.monitorRight, b.post[monoStrip], monitorGain, n);
            }
        }
    }
    if (m.monitorMono)
        for (unsigned j = 0; j < n; ++j)
            b.monitorLeft[j] = b.monitorRight[j] = (b.monitorLeft[j] + b.monitorRight[j]) * 0.5f;
    b.speakerLeft = b.monitorLeft;
    b.speakerRight = b.monitorRight;
    history->delayOutput(auxPatch, m.monitorDelay, b.speakerLeft, n);
    history->delayOutput(auxPatch + 1, m.monitorDelay, b.speakerRight, n);
    history->captureKeys(b,n);
    for (int i = 0; i < patchCount + 2; ++i) {
        const auto& route = i < patchCount ? m.outputs[i] : m.usbRecordRoutes[i - patchCount];
        int sig = route.signal;
        auto tap = route.tap;
        bool post = tap == Tap::postFader;
        auto& source = post ? b.post : tap == Tap::preFader ? b.preFader :
                       tap == Tap::postEq ? b.postEq : tap == Tap::preEq ? b.preEq : b.pre;
        auto& dst = i < patchCount ? b.patched[i] : b.usbRecord[i - patchCount];
        int strip = -1;
        if (sig == mainL || sig == mainR) strip = stereoStrip;
        else if (sig == mainMono) strip = monoStrip;
        else if (sig >= busOut && sig < directOut) strip = busStrip + sig - busOut;
        else if (sig >= directOut && sig < listenL) strip = sig - directOut;
        if (sig == off && i >= auxPatch && i < p16Patch)
            dst = b.auxInsert[i - auxPatch];
        else if (strip >= 0) {
            if (!route.followMute || unmuted[strip])
                dst = strip == stereoStrip ? mainTap(tap, sig == mainR) : source[strip];
        }
        else if (sig == listenL)
            dst = b.monitorLeft;
        else if (sig == listenR)
            dst = b.monitorRight;
        else if (sig == talkOut && live[talkSource])
            std::copy_n(live[talkSource], n, dst.begin());
        if (route.invert)
            for (unsigned j = 0; j < n; ++j) dst[j] = -dst[j];
        if (i < auxPatch) history->delayOutput(i, m.outputDelays[i], dst, n);
    }
}
void Inputs::render(const Mixer& m, std::size_t pos, Stereo* main, std::size_t frames,
                    ProcessingHistory* history) const {
    AudioBlock block;
    std::optional<ProcessingHistory> isolated;
    if (!history) history = &isolated.emplace();
    for (std::size_t offset = 0; offset < frames; offset += blockSize) {
        auto n = unsigned(std::min<std::size_t>(blockSize, frames - offset));
        process(m, pos + offset, block, n, {}, history);
        for (unsigned j = 0; j < n; ++j)
            main[offset + j] = {block.left[j], block.right[j]};
    }
}
} // namespace x32
