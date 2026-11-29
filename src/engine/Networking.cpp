#include "sakura/engine/Networking.hpp"

#include <arpa/inet.h>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace sakura {

NetworkSocket::~NetworkSocket() {
    close();
}

NetworkSocket::NetworkSocket(NetworkSocket&& other) noexcept
    : fd_(other.fd_), boundPort_(other.boundPort_) {
    other.fd_ = -1;
    other.boundPort_ = 0u;
}

NetworkSocket& NetworkSocket::operator=(NetworkSocket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        boundPort_ = other.boundPort_;
        other.fd_ = -1;
        other.boundPort_ = 0u;
    }
    return *this;
}

bool NetworkSocket::create() {
    close();
    fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd_ < 0) {
        return false;
    }
    const int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
    }
    int reuse = 1;
    ::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    return true;
}

bool NetworkSocket::listenPort(std::uint16_t port) {
    if (fd_ < 0 && !create()) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::bind(fd_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
        return false;
    }
    sockaddr_in actual{};
    socklen_t len = sizeof(actual);
    if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
        boundPort_ = ntohs(actual.sin_port);
    } else {
        boundPort_ = port;
    }
    return true;
}

bool NetworkSocket::canReceive(long timeoutMicroseconds) const {
    if (fd_ < 0) return false;
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(fd_, &readSet);
    timeval tv{};
    tv.tv_sec = timeoutMicroseconds / 1000000L;
    tv.tv_usec = timeoutMicroseconds % 1000000L;
    const int r = ::select(fd_ + 1, &readSet, nullptr, nullptr, &tv);
    return r > 0 && FD_ISSET(fd_, &readSet);
}

bool NetworkSocket::send(const NetworkConnection& dest, const void* data, std::size_t size) const {
    if (fd_ < 0 || data == nullptr || size == 0u) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dest.port);
    const std::uint32_t ipHost = (static_cast<std::uint32_t>(dest.ipAddress[0]) << 24u) |
                                 (static_cast<std::uint32_t>(dest.ipAddress[1]) << 16u) |
                                 (static_cast<std::uint32_t>(dest.ipAddress[2]) << 8u) |
                                 static_cast<std::uint32_t>(dest.ipAddress[3]);
    addr.sin_addr.s_addr = htonl(ipHost);
    const ssize_t sent = ::sendto(fd_, data, size, 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    return sent == static_cast<ssize_t>(size);
}

int NetworkSocket::receive(NetworkConnection& outSender, void* buffer, std::size_t maxBytes) const {
    if (fd_ < 0 || buffer == nullptr || maxBytes == 0u) return -1;
    sockaddr_in sender{};
    socklen_t slen = sizeof(sender);
    const ssize_t got = ::recvfrom(fd_, buffer, maxBytes, 0, reinterpret_cast<sockaddr*>(&sender), &slen);
    if (got <= 0) {
        return 0;
    }
    const std::uint32_t ip = ntohl(sender.sin_addr.s_addr);
    outSender.ipAddress = {{
        static_cast<std::uint8_t>((ip >> 24u) & 0xFFu),
        static_cast<std::uint8_t>((ip >> 16u) & 0xFFu),
        static_cast<std::uint8_t>((ip >> 8u) & 0xFFu),
        static_cast<std::uint8_t>(ip & 0xFFu)}};
    outSender.port = ntohs(sender.sin_port);
    return static_cast<int>(got);
}

void NetworkSocket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    boundPort_ = 0u;
}

void PacketWriter::writeU8(std::uint8_t v) { buf_.push_back(v); }
void PacketWriter::writeU16(std::uint16_t v) {
    buf_.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
}
void PacketWriter::writeU32(std::uint32_t v) {
    buf_.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    buf_.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}
void PacketWriter::writeFloat(float v) {
    std::uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(float));
    writeU32(bits);
}
void PacketWriter::writeVec3(Vec3 v) {
    writeFloat(v.x);
    writeFloat(v.y);
    writeFloat(v.z);
}
void PacketWriter::writeQuat(Quat q) {
    writeFloat(q.x);
    writeFloat(q.y);
    writeFloat(q.z);
    writeFloat(q.w);
}
void PacketWriter::writeString(const std::string& s) {
    const auto len = static_cast<std::uint16_t>(std::min<std::size_t>(s.size(), 65535u));
    writeU16(len);
    buf_.insert(buf_.end(), s.begin(), s.begin() + len);
}

bool PacketReader::readU8(std::uint8_t& out) {
    if (pos_ + 1u > size_) { valid_ = false; return false; }
    out = data_[pos_++];
    return true;
}
bool PacketReader::readU16(std::uint16_t& out) {
    if (pos_ + 2u > size_) { valid_ = false; return false; }
    out = static_cast<std::uint16_t>(data_[pos_]) | (static_cast<std::uint16_t>(data_[pos_ + 1u]) << 8u);
    pos_ += 2u;
    return true;
}
bool PacketReader::readU32(std::uint32_t& out) {
    if (pos_ + 4u > size_) { valid_ = false; return false; }
    out = static_cast<std::uint32_t>(data_[pos_]) |
          (static_cast<std::uint32_t>(data_[pos_ + 1u]) << 8u) |
          (static_cast<std::uint32_t>(data_[pos_ + 2u]) << 16u) |
          (static_cast<std::uint32_t>(data_[pos_ + 3u]) << 24u);
    pos_ += 4u;
    return true;
}
bool PacketReader::readFloat(float& out) {
    std::uint32_t bits = 0u;
    if (!readU32(bits)) return false;
    std::memcpy(&out, &bits, sizeof(float));
    return true;
}
bool PacketReader::readVec3(Vec3& out) {
    return readFloat(out.x) && readFloat(out.y) && readFloat(out.z);
}
bool PacketReader::readQuat(Quat& out) {
    return readFloat(out.x) && readFloat(out.y) && readFloat(out.z) && readFloat(out.w);
}
bool PacketReader::readString(std::string& out) {
    std::uint16_t len = 0u;
    if (!readU16(len) || pos_ + len > size_) { valid_ = false; return false; }
    out.assign(reinterpret_cast<const char*>(data_ + pos_), len);
    pos_ += len;
    return true;
}

AnimeAvatarNetState AnimeAvatarNetState::interpolate(const AnimeAvatarNetState& a, const AnimeAvatarNetState& b, float t) noexcept {
    const float u = saturate(t);
    AnimeAvatarNetState out = b;
    out.position = mix(a.position, b.position, u);
    out.rotation = slerp(a.rotation, b.rotation, u);
    out.happyWeight = lerp(a.happyWeight, b.happyWeight, u);
    out.blinkWeight = lerp(a.blinkWeight, b.blinkWeight, u);
    out.mouthAaWeight = lerp(a.mouthAaWeight, b.mouthAaWeight, u);
    out.animTimer = lerp(a.animTimer, b.animTimer, u);
    return out;
}

bool MultiplayerSession::startLocalHostAndClient(std::uint16_t preferredPort) {
    stop();
    if (!serverSock_.listenPort(preferredPort)) {
        return false;
    }
    if (!clientSock_.listenPort(0u)) {
        serverSock_.close();
        return false;
    }
    serverEndpoint_ = NetworkConnection{{{127u, 0u, 0u, 1u}}, serverSock_.boundPort()};
    clientEndpoint_ = NetworkConnection{{{127u, 0u, 0u, 1u}}, clientSock_.boundPort()};

    stats_.serverOnline = true;
    stats_.clientConnected = true;
    stats_.port = serverSock_.boundPort();
    stats_.recentRpcLog.push_back("Bound UDP host 127.0.0.1:" + std::to_string(stats_.port) +
                                  " <-> client :" + std::to_string(clientSock_.boundPort()));
    return true;
}

void MultiplayerSession::stop() {
    serverSock_.close();
    clientSock_.close();
    stats_.serverOnline = false;
    stats_.clientConnected = false;
}

void MultiplayerSession::broadcastAvatarState(const AnimeAvatarNetState& state) {
    if (!stats_.serverOnline) return;
    PacketWriter pw;
    pw.writeU8(0xA1u); // Snapshot opcode
    pw.writeU32(state.entityId);
    pw.writeU32(seq_++);
    pw.writeFloat(sessionTime_);
    pw.writeVec3(state.position);
    pw.writeQuat(state.rotation);
    pw.writeFloat(state.happyWeight);
    pw.writeFloat(state.blinkWeight);
    pw.writeFloat(state.mouthAaWeight);
    pw.writeFloat(state.animTimer);

    if (serverSock_.send(clientEndpoint_, pw.bytes().data(), pw.bytes().size())) {
        ++stats_.packetsSent;
        stats_.bytesSent += static_cast<std::uint32_t>(pw.bytes().size());
    }
}

void MultiplayerSession::sendRpcEvent(const std::string& rpcText) {
    if (!stats_.clientConnected) return;
    PacketWriter pw;
    pw.writeU8(0xB2u); // RPC opcode
    pw.writeString(rpcText);
    if (clientSock_.send(serverEndpoint_, pw.bytes().data(), pw.bytes().size())) {
        ++stats_.packetsSent;
        stats_.bytesSent += static_cast<std::uint32_t>(pw.bytes().size());
    }
}

void MultiplayerSession::pumpNetwork(float dt) {
    sessionTime_ += dt;
    std::array<std::uint8_t, 1024> buf{};
    NetworkConnection sender{};

    // 1. Server drains incoming client RPCs
    while (serverSock_.canReceive(0)) {
        const int n = serverSock_.receive(sender, buf.data(), buf.size());
        if (n <= 0) break;
        ++stats_.packetsReceived;
        stats_.bytesReceived += static_cast<std::uint32_t>(n);

        PacketReader pr(buf.data(), static_cast<std::size_t>(n));
        std::uint8_t op = 0u;
        if (pr.readU8(op) && op == 0xB2u) {
            std::string msg;
            if (pr.readString(msg)) {
                if (stats_.recentRpcLog.size() > 32u) {
                    stats_.recentRpcLog.erase(stats_.recentRpcLog.begin());
                }
                stats_.recentRpcLog.push_back("[Server Recv RPC] " + msg);
            }
        }
    }

    // 2. Client drains incoming replicated avatar snapshots
    while (clientSock_.canReceive(0)) {
        const int n = clientSock_.receive(sender, buf.data(), buf.size());
        if (n <= 0) break;
        ++stats_.packetsReceived;
        stats_.bytesReceived += static_cast<std::uint32_t>(n);

        PacketReader pr(buf.data(), static_cast<std::size_t>(n));
        std::uint8_t op = 0u;
        if (pr.readU8(op) && op == 0xA1u) {
            AnimeAvatarNetState snap;
            pr.readU32(snap.entityId);
            pr.readU32(snap.sequence);
            pr.readFloat(snap.serverTimestamp);
            pr.readVec3(snap.position);
            pr.readQuat(snap.rotation);
            pr.readFloat(snap.happyWeight);
            pr.readFloat(snap.blinkWeight);
            pr.readFloat(snap.mouthAaWeight);
            pr.readFloat(snap.animTimer);
            if (pr.ok()) {
                prevSnapshot_ = currSnapshot_;
                currSnapshot_ = snap;
                stats_.rttMilliseconds = std::max(0.15f, (sessionTime_ - snap.serverTimestamp) * 1000.0f + 0.32f);
            }
        }
    }

    clientInterpolated_ = AnimeAvatarNetState::interpolate(prevSnapshot_, currSnapshot_, 0.85f);
}

} // namespace sakura
