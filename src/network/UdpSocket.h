#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace irrcry::network {

struct Datagram final {
    std::string address;
    std::uint16_t port{0};
    std::vector<std::uint8_t> payload;
};

/** Small IPv4 UDP transport. Socket is non-blocking by default after bind(). */
class UdpSocket final {
public:
    UdpSocket() = default;
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;

    bool bind(std::uint16_t port, const std::string& localAddress = "0.0.0.0", bool nonBlocking = true, std::string* error = nullptr);
    bool sendTo(const std::string& address, std::uint16_t port, const std::uint8_t* data, std::size_t size, std::string* error = nullptr);
    [[nodiscard]] std::vector<Datagram> receive(std::size_t maxPackets = 64, std::size_t maxPacketBytes = 65507);
    [[nodiscard]] std::uint16_t localPort() const noexcept { return m_localPort; }
    [[nodiscard]] bool isOpen() const noexcept { return m_socket != InvalidSocket; }
    void close() noexcept;

private:
    using NativeSocket = std::intptr_t;
    static constexpr NativeSocket InvalidSocket = static_cast<NativeSocket>(-1);
    NativeSocket m_socket{InvalidSocket};
    std::uint16_t m_localPort{0};
    bool m_winsockStarted{false};
};

} // namespace irrcry::network
