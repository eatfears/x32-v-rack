#pragma once
#include "platform/sockets.h"
#include "platform/udp_packet_info.h"
#include "signal/rta.h"
#include "console/control.h"
#include <memory>
#include <map>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace x32 { struct ConsoleSetup; struct MeterLevels; }
std::string oscReply(std::string_view packet, x32::Mixer& mixer, bool& changed,
                     x32::ConsoleSetup* setup = nullptr, const char* networkAddress = "127.0.0.1");

class Osc {
public:
    Osc();
    bool open(HWND receiver, UINT message, x32::ConsoleControl* console = nullptr, unsigned short port = 10023);
    unsigned short port() const;
    SOCKET nativeSocket() const { return socketHandle; }
    void syncCable(HWND receiver, UINT message, x32::ConsoleControl& console, ULONGLONG now, unsigned short port = 10023);
    bool hasRemoteClient(ULONGLONG now) const;
    x32::RtaTap rtaTap(const x32::Mixer&, int selected) const;
    void close();
    bool poll(x32::Mixer& mixer, x32::ConsoleSetup& setup);
    void sendChanges(x32::Mixer&, x32::ConsoleSetup&);
    void sendMeters(const x32::MeterLevels&, x32::Stereo main, x32::Mixer&, x32::ConsoleSetup&, int selected);
    ~Osc();
private:
    struct State;
    std::unique_ptr<State> state;
    x32::ConsoleControl* control = nullptr;
    int rtaSource = -1;
    struct MeterSubscription {
        sockaddr_in peer;
        std::string alias;
        int bank, first, second, intervalMs;
        ULONGLONG next, expires;
        std::vector<std::string> fields;
    };
    struct UpdateOrder { bool operator()(const std::string&,const std::string&) const; };
    struct RemoteClient {
        sockaddr_in peer;
        ULONGLONG expires;
        std::map<std::string,std::string,UpdateOrder> pending;
    };
    std::vector<RemoteClient> remotes;
    std::vector<std::pair<std::string, std::string>> remoteValues;
    ULONGLONG nextChanges = 0;
    void remoteRequest(std::string_view packet, const sockaddr_in& peer, x32::Mixer&, x32::ConsoleSetup&);
    std::vector<MeterSubscription> subscriptions;
    void flushUpdates();
    std::string request(std::string_view, x32::Mixer&, x32::ConsoleSetup&, const sockaddr_in&, bool&);
    void meterRequest(std::string_view packet, const sockaddr_in& peer);
    SOCKET socketHandle = INVALID_SOCKET;
    UdpPacketInfo packetInfo;
    int sendPacket(const sockaddr_in& peer, std::string_view packet) const;
    std::optional<x32::NetworkRoute> route;
    void updateRoute(const x32::NetworkRoute& next);
    void resetClients();
    ULONGLONG nextNetworkCheck = 0;
    ULONGLONG retryAt = 0;
    bool initialized = false;
    std::ofstream trace;
    unsigned tracedPackets = 0;
};
