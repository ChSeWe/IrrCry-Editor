#include "network/UdpSocket.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    irrcry::network::UdpSocket receiver, sender;
    std::string error;
    assert(receiver.bind(0, "127.0.0.1", true, &error));
    assert(receiver.localPort() != 0);
    assert(sender.bind(0, "127.0.0.1", true, &error));
    const std::uint8_t message[] = {'o','k'};
    assert(sender.sendTo("127.0.0.1", receiver.localPort(), message, sizeof(message), &error));
    for (int i = 0; i < 100; ++i) {
        const auto packets = receiver.receive();
        if (!packets.empty()) {
            assert(packets.front().payload.size() == 2u);
            assert(packets.front().payload[0] == 'o' && packets.front().payload[1] == 'k');
            std::cout << "UDP loopback test passed.\n";
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::cerr << "UDP loopback packet was not received.\n";
    return 1;
}
