#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rage {

struct UdpDatagram {
  std::vector<std::byte> payload;
  std::string senderAddress;
  std::uint16_t senderPort{0};
};

class UdpSocket final {
public:
  UdpSocket() = default;
  ~UdpSocket();
  UdpSocket(const UdpSocket&) = delete;
  UdpSocket& operator=(const UdpSocket&) = delete;

  bool open(std::uint16_t localPort, std::string* error = nullptr);
  bool sendTo(const std::string& host, std::uint16_t port,
              std::span<const std::byte> payload, std::string* error = nullptr) const;
  [[nodiscard]] std::optional<UdpDatagram> receive(
    std::chrono::milliseconds timeout, std::size_t maximumBytes = 65507,
    std::string* error = nullptr) const;
  void close();
  [[nodiscard]] bool isOpen() const noexcept { return socket_ != INVALID_SOCKET; }

private:
  SOCKET socket_{INVALID_SOCKET};
  bool winsockStarted_{false};
};

} // namespace rage
