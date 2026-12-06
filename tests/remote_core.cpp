#include "remote/osc.h"
#include <iostream>
#include <stdexcept>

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
        std::cout << "OSC works without the panel or bundled resources\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
