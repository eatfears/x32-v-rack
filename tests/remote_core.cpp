#include "remote/osc.h"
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
