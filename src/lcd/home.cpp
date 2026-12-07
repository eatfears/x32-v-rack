#include "home.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace x32 {
using C = HomeControl;
std::wstring decimal(float v, int precision) {
    wchar_t result[32];
    swprintf_s(result, L"%.*f", precision, v);
    return result;
}
std::wstring lcdPan(int p) {
    return (p > 0 ? L"+" : L"") + std::to_wstring(2 * p);
}
std::wstring insertName(int i) {
    if (!i)
        return L"OFF";
    if (i >= firstAuxInsertSlot)
        return L"Aux " + std::to_wstring(i - firstAuxInsertSlot + 1);
    return L"FX " + std::to_wstring((i + 1) / 2) + (i % 2 ? L"L" : L"R");
}
void HomePage::sync(const Mixer &m, int id) {
    keyCandidate = -1;
    if (id < fxStrip)
        source = m.sourceSlot[id];
    insert = m.channel(id).processing.insert;
    if (id >= busStrip && id < matrixStrip)
        busTap = int(m.channel(0).taps[(id - busStrip) / 2]);
}
HomeControl HomePage::binding(int id, const rackart::PanelView &v, int e, const Mixer &m) const {
    bool input = id < auxStrip, aux = id >= auxStrip && id < busStrip,
         bus = id >= busStrip && id < matrixStrip;
    if (v.tab == 0 && !v.layer) {
        const C row[] = {id >= fxStrip ? C::link : C::gain, input ? C::gate : C::none,
                         aux ? C::none : C::insertPosition, aux ? C::eq : C::dynamicsPosition,
                         aux ? C::none : C::compressor,     C::pan};
        return row[e];
    }
    if (v.tab == 0) {
        const C row[] = {C::selectStrip, id < fxStrip ? C::polarity : C::none,
                         C::dcaGroup,    C::muteGroup,
                         C::solo,        C::fader};
        return row[e];
    }
    if (v.tab == 1) {
        const C row[] = {id >= fxStrip ? C::link : C::gain,
                         input ? C::lowCut : C::none,
                         bus            ? C::busConfig
                         : id < fxStrip ? C::source
                                        : C::none,
                         input ? C::delay : C::none,
                         aux ? C::none : C::insertPosition,
                         aux ? C::none : C::insertSlot};
        return row[e];
    }
    if (v.tab == 5) {
        int count = sendCount(id);
        if (count == 16 && e >= 4)
            return e == 5 ? C::scroll : C::none;
        if (!v.layer)
            return C::sendLevel;
        if (!(e % 2))
            return C::sendTap;
        return m.linked((count == 16 ? busStrip : matrixStrip) + v.sendStart + e) ? C::sendPan : C::none;
    }
    if (v.tab == 6) {
        const C row[] = {id < matrixStrip ? C::pan : C::none,
                         id < matrixStrip ? C::mono : C::none,
                         C::none,
                         C::none,
                         C::solo,
                         C::fader};
        return row[e];
    }
    return C::none;
}
int HomePage::edit(int id, rackart::PanelView &v, int e, int steps, bool push, Mixer &m) {
    if (processingTab(id,v.tab)) {
        if (v.tab == 4 && e == 5 && !push)
            v.layer = moveBand(id,m.channel(id).processing,v.layer,steps);
        else editProcessing(id,v,e,steps,push,m);
        return id;
    }
    auto &ch = m.channel(id);
    auto &p = ch.processing;
    int k = v.sendStart + e;
    auto change = [&](int &n, int lo, int hi, int increment = 1) {
        n = std::clamp(n + steps * increment, lo, hi);
    };
    auto fader = [&](Fader &f) { f.setStep(f.step() + steps * 5); };
    int src = m.input(id);
    switch (binding(id, v, e, m)) {
    case C::gain:
        if (!push) {
            m.adjustGain(id, steps);
            break;
        }
        [[fallthrough]];
    case C::link:
        if (push)
            m.setLinked(id, !m.linked(id));
        break;
    case C::gate:
        if (push)
            p.gate = !p.gate;
        else
            change(p.gateThreshold, -800, 0, 5);
        break;
    case C::insertPosition:
        if (push)
            p.insertOn = !p.insertOn;
        else
            p.insertPost = steps > 0;
        break;
    case C::dynamicsPosition:
        if (!push) {
            p.dynamicsPost = steps > 0;
            break;
        }
        [[fallthrough]];
    case C::eq:
        if (push)
            p.eq = !p.eq;
        break;
    case C::compressor:
        if (push)
            p.compressor = !p.compressor;
        else
            change(p.compThreshold, -600, 0, 5);
        break;
    case C::pan:
        if (push)
            ch.mainLR = !ch.mainLR;
        else
            m.setPan(id, m.pan(id) + steps);
        break;
    case C::selectStrip:
        if (!push)
            return std::clamp(id + steps, 0, monoStrip);
        if (src < localCount)
            m.phantom[src] = !m.phantom[src];
        break;
    case C::polarity:
        if (push)
            p.reverse = !p.reverse;
        break;
    case C::dcaGroup:
        if (push)
            ch.dcaMask ^= 1u << v.dca;
        else
            change(v.dca, 0, 7);
        break;
    case C::muteGroup:
        if (push)
            p.muteMask ^= 1u << v.muteGroup;
        else
            change(v.muteGroup, 0, 5);
        break;
    case C::solo:
        if (push)
            m.setSolo(id, !ch.solo);
        break;
    case C::fader:
        if (push)
            m.level(id).on = !m.level(id).on;
        else
            fader(m.level(id).fader);
        break;
    case C::lowCut:
        if (push)
            p.lowCut = !p.lowCut;
        else
            change(p.lowCutStep, 0, 100);
        break;
    case C::source:
        if (push)
            m.sourceSlot[id] = source;
        else
            change(source, 0, matrixStrip);
        break;
    case C::delay:
        if (push)
            p.delay = !p.delay;
        else
            change(p.delayTenths, 3, 5000);
        break;
    case C::insertSlot:
        if (push)
            m.assignInsert(id,insert);
        else
            change(insert, 0, maxInsertSlot);
        break;
    case C::busConfig:
        if (push)
            for (int i = 0; i < busStrip; ++i)
                m.channels[i].taps[(id - busStrip) / 2] = Tap(busTap);
        else
            change(busTap, 0, int(Tap::subgroup));
        break;
    case C::mono:
        if (push)
            ch.mono = !ch.mono;
        else
            fader(ch.monoLevel);
        break;
    case C::sendLevel: {
        auto &send = m.send(id, k).level;
        if (push)
            send.on = !send.on;
        else if (ch.taps[k / 2] != Tap::subgroup)
            fader(send.fader);
        break;
    }
    case C::sendTap:
        ch.taps[k / 2] = Tap(
            std::clamp(int(ch.taps[k / 2]) + steps, 0, int(id < busStrip ? Tap::subgroup : Tap::postFader)));
        break;
    case C::sendPan:
        m.setPan(id, m.pan(id,k) + steps,k);
        break;
    case C::scroll:
        if (push)
            v.sendStart = v.sendStart == 12 ? 0 : std::min(v.sendStart + 4, 12);
        else
            change(v.sendStart, 0, 12, 2);
        break;
    case C::none:
        break;
    }
    return id;
}
lcd::Encoder HomePage::legend(int id, const rackart::PanelView &v, int e, const Mixer &m) const {
    if (processingTab(id,v.tab)) return processingLegend(id,v,e,m);
    const auto &ch = m.channel(id);
    const auto &p = ch.processing;
    int src = m.input(id), k = v.sendStart + e;
    auto position = [](int n, int lo, int hi) { return float(n - lo) / (hi - lo); };
    auto db = [](const Fader &f) { return f.step() ? decimal(f.db()) + L" dB" : L"−∞ dB"; };
    auto pre = [](bool post) { return post ? L"POST" : L"PRE"; };
    switch (binding(id, v, e, m)) {
    case C::gain: {
        bool ha = id < channelCount && src < localCount;
        float value = ha ? m.headAmp[src] / 10.f : p.trimStep / 4.f;
        return {ha ? L"Gain" : L"Trim", decimal(value, ha ? 1 : 2), L"Link",
                ha ? (value + 12) / 72 : (value + 18) / 36, m.linked(id), {}, {}, L"dB"};
    }
    case C::link:
        return {{}, {}, L"Link", -1, m.linked(id)};
    case C::gate:
        return {L"Threshold", decimal(p.gateThreshold / 10.f) + L" dB", L"Gate",
                position(p.gateThreshold, -800, 0), p.gate};
    case C::insertPosition:
        return {v.tab ? L"Ins Pos" : L"Insert", pre(p.insertPost), L"Insert", float(p.insertPost),
                p.insertOn};
    case C::dynamicsPosition:
        return {L"Dynamics", pre(p.dynamicsPost), L"EQ", float(p.dynamicsPost), p.eq};
    case C::eq:
        return {{}, {}, L"EQ", -1, p.eq};
    case C::compressor:
        return {L"Threshold", decimal(p.compThreshold / 10.f) + L" dB", L"Dynamics",
                position(p.compThreshold, -600, 0), p.compressor};
    case C::pan:
        return {m.linked(id) ? L"Balance" : L"Pan", lcdPan(m.pan(id)), L"LR", position(m.pan(id), -50, 50),
                ch.mainLR};
    case C::selectStrip:
        return {L"Channel", stripName(id), src < localCount ? L"+48 V" : L"", position(id, 0, monoStrip),
                src < localCount && m.phantom[src]};
    case C::polarity:
        return {{}, {}, L"Ø Reverse", -1, p.reverse};
    case C::dcaGroup:
        return {L"DCA Group", std::to_wstring(v.dca + 1), L"Assign", v.dca / 7.f,
                bool(ch.dcaMask & (1u << v.dca))};
    case C::muteGroup:
        return {L"Mute Group", std::to_wstring(v.muteGroup + 1), L"Assign", v.muteGroup / 5.f,
                bool(p.muteMask & (1u << v.muteGroup))};
    case C::solo:
        return {{}, {}, L"Solo", -1, ch.solo};
    case C::fader:
        return {L"Fader", db(m.level(id).fader), L"Mute", m.level(id).fader.normalized(), !m.level(id).on};
    case C::lowCut:
        return {L"Lo Cut", decimal(p.lowCutHz(), 0), L"Lo Cut", p.lowCutStep / 100.f, p.lowCut, {}, {}, L"Hz"};
    case C::source:
        return {L"Source", slotName(source), L"Select", source / float(matrixStrip)};
    case C::delay:
        return {L"Delay", decimal(p.delayTenths / 10.f), L"Delay", p.delayTenths / 5000.f, p.delay, {}, {}, L"ms"};
    case C::insertSlot:
        return {L"Insert", insertName(insert), L"Connect", float(insert) / maxInsertSlot};
    case C::busConfig:
        return {L"Send Pos.", tapName(Tap(busTap)), L"Bus Sends", busTap / 5.f};
    case C::mono:
        return {L"Mono Lvl", db(ch.monoLevel), L"Mono", ch.monoLevel.normalized(), ch.mono};
    case C::sendLevel: {
        const auto &send = m.send(id, k).level;
        if (ch.taps[k / 2] == Tap::subgroup)
            return {{}, {}, L"Mute", -1, !send.on};
        return {L"Level " + channelNumber(k), db(send.fader), L"Mute", send.fader.normalized(), !send.on};
    }
    case C::sendTap:
        return {L"Signal Tap", tapName(ch.taps[k / 2]), {}, int(ch.taps[k / 2]) / 5.f};
    case C::sendPan:
        return {L"Pan", lcdPan(m.pan(id,k)), {}, position(m.pan(id,k), -50, 50)};
    case C::scroll:
        return {L"Scroll", std::to_wstring(v.sendStart + 1) + L".." + std::to_wstring(v.sendStart + 4),
                L"Jump +4", v.sendStart / 12.f};
    case C::none:
        return {};
    }
    return {};
}
} // namespace x32
