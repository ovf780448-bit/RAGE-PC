#include "network/UdpSocket.hpp"

#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <limits>

namespace rage {

UdpSocket::~UdpSocket() {
  close();
}

bool UdpSocket::open(std::uint16_t localPort, std::string* error) {
  close();
  WSADATA data{};
  const int startup = WSAStartup(MAKEWORD(2, 2), &data);
  if (startup != 0) {
    if (error) *error = "WSAStartup failed: " + std::to_string(startup);
    return false;
  }
  winsockStarted_ = true;

  socket_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (socket_ == INVALID_SOCKET) {
    if (error) *error = "UDP socket creation failed: " + std::to_string(WSAGetLastError());
    close();
    return false;
  }

  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = htons(localPort);
  if (bind(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
    if (error) *error = "UDP bind failed: " + std::to_string(WSAGetLastError());
    close();
    return false;
  }
  if (error) error->clear();
  return true;
}

bool UdpSocket::sendTo(const std::string& host, std::uint16_t port,
                       std::span<const std::byte> payload, std::string* error) const {
  if (socket_ == INVALID_SOCKET) {
    if (error) *error = "UDP socket is not open.";
    return false;
  }
  if (payload.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    if (error) *error = "UDP payload is too large.";
    return false;
  }

  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  addrinfo* addresses = nullptr;
  const std::string service = std::to_string(port);
  const int lookup = getaddrinfo(host.c_str(), service.c_str(), &hints, &addresses);
  if (lookup != 0) {
    if (error) *error = "UDP destination lookup failed: " + std::to_string(lookup);
    return false;
  }

  bool sent = false;
  int lastError = 0;
  for (auto* address = addresses; address; address = address->ai_next) {
    const int result = sendto(socket_, reinterpret_cast<const char*>(payload.data()),
      static_cast<int>(payload.size()), 0, address->ai_addr,
      static_cast<int>(address->ai_addrlen));
    if (result == static_cast<int>(payload.size())) {
      sent = true;
      break;
    }
    lastError = WSAGetLastError();
  }
  freeaddrinfo(addresses);
  if (!sent && error) *error = "UDP send failed: " + std::to_string(lastError);
  else if (error) error->clear();
  return sent;
}

std::optional<UdpDatagram> UdpSocket::receive(
    std::chrono::milliseconds timeout, std::size_t maximumBytes, std::string* error) const {
  if (socket_ == INVALID_SOCKET) {
    if (error) *error = "UDP socket is not open.";
    return std::nullopt;
  }
  maximumBytes = std::clamp<std::size_t>(maximumBytes, 1U, 65507U);
  fd_set readable;
  FD_ZERO(&readable);
  FD_SET(socket_, &readable);
  const auto microseconds = std::clamp<std::int64_t>(
    std::chrono::duration_cast<std::chrono::microseconds>(timeout).count(), 0, 60'000'000);
  timeval wait{};
  wait.tv_sec = static_cast<long>(microseconds / 1'000'000);
  wait.tv_usec = static_cast<long>(microseconds % 1'000'000);
  const int ready = select(0, &readable, nullptr, nullptr, &wait);
  if (ready == 0) {
    if (error) error->clear();
    return std::nullopt;
  }
  if (ready == SOCKET_ERROR) {
    if (error) *error = "UDP select failed: " + std::to_string(WSAGetLastError());
    return std::nullopt;
  }

  UdpDatagram datagram;
  datagram.payload.resize(maximumBytes);
  sockaddr_storage sender{};
  int senderLength = sizeof(sender);
  const int received = recvfrom(socket_, reinterpret_cast<char*>(datagram.payload.data()),
    static_cast<int>(datagram.payload.size()), 0,
    reinterpret_cast<sockaddr*>(&sender), &senderLength);
  if (received == SOCKET_ERROR) {
    if (error) *error = "UDP receive failed: " + std::to_string(WSAGetLastError());
    return std::nullopt;
  }
  datagram.payload.resize(static_cast<std::size_t>(received));

  std::array<char, NI_MAXHOST> host{};
  std::array<char, NI_MAXSERV> service{};
  if (getnameinfo(reinterpret_cast<const sockaddr*>(&sender), senderLength,
      host.data(), static_cast<DWORD>(host.size()), service.data(),
      static_cast<DWORD>(service.size()), NI_NUMERICHOST | NI_NUMERICSERV) == 0) {
    datagram.senderAddress = host.data();
    datagram.senderPort = static_cast<std::uint16_t>(std::stoi(service.data()));
  }
  if (error) error->clear();
  return datagram;
}

void UdpSocket::close() {
  if (socket_ != INVALID_SOCKET) {
    closesocket(socket_);
    socket_ = INVALID_SOCKET;
  }
  if (winsockStarted_) {
    WSACleanup();
    winsockStarted_ = false;
  }
}

} // namespace rage
