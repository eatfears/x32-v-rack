#include "remote/osc.h"
#include "platform/host_network.h"
#include <iostream>
#include <stdexcept>
#ifdef __APPLE__
#include "platform/macos/socket_reader.h"
#endif

// This executable intentionally links no panel library or graphics resources.
int main() {
    try {
        Osc remote;
        x32::Mixer mixer;
        x32::ConsoleSetup setup;
        auto append = [](std::string& packet, const std::string& value) {
            packet += value;
            packet.resize((packet.size() + 4) & ~std::size_t(3), '\0');
        };
        std::string packet;
        append(packet, "/ch/01/mix/on");
        append(packet, ",i");
        packet.append(4, '\0');
        bool changed = false;
        auto reply = oscReply(packet, mixer, changed, &setup);
        if (reply.empty() || !changed || mixer.level(0).on)
            throw std::runtime_error("headless OSC changes mixer state");
        packet.clear();
        append(packet, "/xinfo");
        changed = false;
        reply = oscReply(packet, mixer, changed, &setup);
        if (reply.find("X32RACK") == std::string::npos || changed)
            throw std::runtime_error("headless discovery preserves the mixer");
        packet.clear();
        append(packet,"/");append(packet,",s");append(packet,"config/dp48 %0101 0 AESB\n");
        changed=false;
        if (oscReply(packet,mixer,changed,&setup).empty() || !changed ||
            setup.dp48.scope!=7 || setup.dp48.port!=1)
            throw std::runtime_error("DP48 aggregate setup from editor");
        packet.clear();
        append(packet,"/config/dp48/assign/48");append(packet,",i");
        packet.append(3,'\0');packet.push_back(12);
        if (oscReply(packet,mixer,changed,&setup).empty() || setup.dp48.assign.back()!=12)
            throw std::runtime_error("DP48 assignment write");
        packet.clear();
        append(packet,"/node");append(packet,",s");append(packet,"config/dp48/assign");
        if (oscReply(packet,mixer,changed,&setup).find(" 12\n")==std::string::npos)
            throw std::runtime_error("DP48 assignment node reflects OSC write");
        packet.clear();
        append(packet,"/config/dp48/grpname/12");append(packet,",s");append(packet,"Monitor");
        if (oscReply(packet,mixer,changed,&setup).empty() || setup.dp48.names.back()!="Monitor")
            throw std::runtime_error("DP48 group name write");
        setup.dhcp = 0;
        setup.addresses = {};
        setup.addressDraft = setup.addresses[0];
        packet.clear();
        append(packet, "/-prefs/ip/dhcp");
        append(packet, ",i");
        packet.append(3, '\0');
        packet.push_back('\1');
        reply = oscReply(packet, mixer, changed, &setup);
        if (reply.empty() || !changed || !setup.dhcp || setup.addressDraft || setup.addresses != decltype(setup.addresses){})
            throw std::runtime_error("enabling DHCP without a cable must leave all IPv4 fields unassigned");
        setup.networkLink = true;
        reply = oscReply(packet, mixer, changed, &setup);
        const auto host = x32::hostNetwork();
        if (reply.empty() || setup.host.mac != host.mac ||
            setup.addresses[0] != host.ip || setup.addresses[1] != host.mask || setup.addresses[2] != host.gateway)
            throw std::runtime_error("enabling DHCP over OSC refreshes the network configuration");
        x32::ConsoleSetup lan;
        lan.networkLink = true;
        lan.host.ip = lan.addresses[0] = {192, 0, 2, 10};
        lan.addresses[1] = {255, 255, 255, 0};
        lan.host.gateway = {192, 0, 2, 1};
        lan.host.interfaceIndex = 7;
        const auto local = lan.networkRoute();
        const auto neighbour = local.ip + 1, distant = local.ip + 256;
        const auto broadcast = local.ip | ~local.mask;
        if (!local.accepts(neighbour, local.ip, 7) || !local.accepts(neighbour, broadcast, 7) ||
            !local.accepts(neighbour, UINT32_MAX, 7) || local.accepts(neighbour, broadcast, 8) ||
            local.accepts(neighbour, neighbour, 7) || local.accepts(distant, local.ip, 7))
            throw std::runtime_error("OSC unicast, broadcast and subnet reachability");
        lan.addresses[2] = {192, 0, 2, 99};
        if (!lan.networkRoute().accepts(neighbour, local.ip, 7) || lan.networkRoute().accepts(distant, local.ip, 7))
            throw std::runtime_error("an unusable gateway only prevents routed replies");
        lan.addresses[2] = lan.host.gateway;
        if (!lan.networkRoute().accepts(distant, local.ip, 7)) throw std::runtime_error("routed replies via host gateway");
        lan.addresses[1] = {255, 0, 255, 0};
        if (lan.networkRoute().ip) throw std::runtime_error("non-contiguous subnet mask disables OSC");
#ifdef __APPLE__
        packet.clear();
        append(packet, "/ch/01/mix/fader");
        reply = oscReply(packet, mixer, changed, &setup);
        if (!remote.open(nullptr, 0, nullptr, 0))
            throw std::runtime_error("open isolated OSC listener");
        SocketReader reader;
        unsigned callbacks = 0;
        reader.watch(remote.nativeSocket(), [&] {
            ++callbacks;
            remote.poll(mixer, setup);
        });
        SOCKET client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (client == INVALID_SOCKET) throw std::runtime_error("create OSC client");
        WSAAsyncSelect(client, nullptr, 0, FD_READ);
        sockaddr_in server{};
        server.sin_family = AF_INET;
        server.sin_port = htons(remote.port());
        server.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        auto send = [&] {
            if (sendto(client, packet.data(), int(packet.size()), 0,
                       reinterpret_cast<sockaddr*>(&server), sizeof(server)) != int(packet.size()))
                throw std::runtime_error("send isolated OSC query");
        };
        auto receive = [&] {
            const auto deadline = GetTickCount64() + 2000;
            char bytes[4096];
            while (GetTickCount64() < deadline) {
                const int size = recv(client, bytes, sizeof(bytes), 0);
                if (size > 0) {
                    if (std::string(bytes, size) != reply)
                        throw std::runtime_error("readiness reply differs from OSC value");
                    return;
                }
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
            }
            throw std::runtime_error("OSC readiness must work without a UI timer");
        };
        const auto started = GetTickCount64();
        for (int i = 0; i < 256; ++i) { send(); receive(); }
        std::cout << "256 sequential OSC replies without UI ticks: "
                  << GetTickCount64() - started << " ms\n";
        // More than one poll batch must rearm readiness even with no new sends.
        for (int i = 0; i < 96; ++i) send();
        for (int i = 0; i < 96; ++i) receive();
        if (callbacks < 259) throw std::runtime_error("OSC readiness rearmed between batches");
        reader.reset();
        reader.watch(remote.nativeSocket(), [&] { remote.poll(mixer, setup); });
        send(); receive();
        reader.reset();
        closesocket(client);
#endif
        std::cout << "OSC works without the panel or bundled resources\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
