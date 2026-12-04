#include "sakura/engine/Networking.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <winsock2.h>
#    include <ws2tcpip.h>
using SocketLength = int;
#else
#    include <arpa/inet.h>
#    include <fcntl.h>
#    include <netinet/in.h>
#    include <sys/select.h>
#    include <sys/socket.h>
#    include <unistd.h>
using SocketLength = socklen_t;
#endif

namespace sakura {

namespace {

// Winsock needs a process-wide init before the first socket call and a matching cleanup; POSIX needs
// nothing. Doing it once here keeps the rest of the file free of #ifdefs.
bool ensureSocketRuntime() {
#if defined(_WIN32)
    static const bool initialised = [] {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    return initialised;
#else
    return true;
#endif
}

#if defined(_WIN32)
using NativeSocket = SOCKET;
constexpr NativeSocket kNativeInvalid = INVALID_SOCKET;
// Also winsock's socklen_t is `int`, POSIX's is its own type; SocketLength is picked above.
#else
using NativeSocket = int;
constexpr NativeSocket kNativeInvalid = -1;
#endif

NativeSocket toNative(sakura::SocketHandle handle) { return static_cast<NativeSocket>(handle); }
sakura::SocketHandle fromNative(NativeSocket handle) { return static_cast<sakura::SocketHandle>(handle); }

void closeHandle(sakura::SocketHandle handle) {
#if defined(_WIN32)
    ::closesocket(static_cast<SOCKET>(handle));
#else
    ::close(handle);
#endif
}

} // namespace

NetworkSocket::~NetworkSocket() {
    close();
}

NetworkSocket::NetworkSocket(NetworkSocket&& other) noexcept
    : fd_(other.fd_), boundPort_(other.boundPort_) {
    other.fd_ = kInvalidHandle;
    other.boundPort_ = 0u;
}

NetworkSocket& NetworkSocket::operator=(NetworkSocket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        boundPort_ = other.boundPort_;
        other.fd_ = kInvalidHandle;
        other.boundPort_ = 0u;
    }
    return *this;
}

bool NetworkSocket::create() {
    close();
    if (!ensureSocketRuntime()) return false;
    const auto handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle == kNativeInvalid) return false;
    fd_ = fromNative(handle);
#if defined(_WIN32)
    u_long nonBlocking = 1;
    ::ioctlsocket(handle, FIONBIO, &nonBlocking);
    int reuse = 1;
    ::setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#else
    const int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags >= 0) ::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
    int reuse = 1;
    ::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
    return true;
}

bool NetworkSocket::listenPort(std::uint16_t port) {
    if (!isValid() && !create()) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::bind(toNative(fd_), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) return false;
    sockaddr_in actual{};
    SocketLength len = sizeof(actual);
    if (::getsockname(toNative(fd_), reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
        boundPort_ = ntohs(actual.sin_port);
    } else {
        boundPort_ = port;
    }
    return true;
}

bool NetworkSocket::canReceive(long timeoutMicroseconds) const {
    if (!isValid()) return false;
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(toNative(fd_), &readSet);
    timeval tv{};
    tv.tv_sec = static_cast<long>(timeoutMicroseconds / 1000000L);
    tv.tv_usec = static_cast<long>(timeoutMicroseconds % 1000000L);
    // Winsock ignores the first argument of select(); POSIX needs the highest descriptor + 1.
#if defined(_WIN32)
    const int ready = ::select(0, &readSet, nullptr, nullptr, &tv);
#else
    const int ready = ::select(fd_ + 1, &readSet, nullptr, nullptr, &tv);
#endif
    return ready > 0 && FD_ISSET(toNative(fd_), &readSet) != 0;
}

bool NetworkSocket::send(const NetworkConnection& dest, const void* data, std::size_t size) const {
    if (!isValid() || data == nullptr || size == 0u) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dest.port);
    const std::uint32_t ipHost = (static_cast<std::uint32_t>(dest.ipAddress[0]) << 24u) |
                                 (static_cast<std::uint32_t>(dest.ipAddress[1]) << 16u) |
                                 (static_cast<std::uint32_t>(dest.ipAddress[2]) << 8u) |
                                 static_cast<std::uint32_t>(dest.ipAddress[3]);
    addr.sin_addr.s_addr = htonl(ipHost);
    const auto buffer = static_cast<const char*>(data);
    const auto sent = ::sendto(toNative(fd_), buffer, static_cast<int>(size), 0,
                               reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    return sent == static_cast<decltype(sent)>(size);
}

int NetworkSocket::receive(NetworkConnection& outSender, void* buffer, std::size_t maxBytes) const {
    if (!isValid() || buffer == nullptr || maxBytes == 0u) return -1;
    sockaddr_in sender{};
    SocketLength slen = sizeof(sender);
    const auto got = ::recvfrom(toNative(fd_), static_cast<char*>(buffer), static_cast<int>(maxBytes), 0,
                                reinterpret_cast<sockaddr*>(&sender), &slen);
    if (got <= 0) return 0;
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
    if (isValid()) {
        closeHandle(fd_);
        fd_ = kInvalidHandle;
    }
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

// ============================================================================
// Phase-4 Production Multiplayer Netcode Implementations
// ============================================================================
namespace {
constexpr std::uint8_t kReliableMagic = 0xC7u;

bool seqGreaterThan(std::uint16_t s1, std::uint16_t s2) noexcept {
    return ((s1 > s2) && (static_cast<std::uint16_t>(s1 - s2) <= 32768u)) ||
           ((s1 < s2) && (static_cast<std::uint16_t>(s2 - s1) > 32768u));
}
} // namespace

void ReliableUdpChannel::queueReliableMessage(const std::vector<std::uint8_t>& payload, float /*currentTimeSec*/) {
    const std::size_t totalLen = payload.size();
    const std::size_t fragCount = std::max<std::size_t>(1u, (totalLen + kMaxFragmentPayload - 1u) / kMaxFragmentPayload);
    const std::uint16_t msgId = nextMsgId_++;

    for (std::size_t f = 0u; f < fragCount; ++f) {
        const std::size_t off = f * kMaxFragmentPayload;
        const std::size_t len = std::min(kMaxFragmentPayload, totalLen - off);
        OutgoingPacket pkt{};
        pkt.seq = nextSeq_++;
        pkt.msgId = msgId;
        pkt.fragIndex = static_cast<std::uint8_t>(f);
        pkt.fragTotal = static_cast<std::uint8_t>(fragCount);
        pkt.lastSentTime = -10.0f;
        pkt.payload.assign(payload.begin() + static_cast<std::ptrdiff_t>(off),
                           payload.begin() + static_cast<std::ptrdiff_t>(off + len));
        pendingOut_.push_back(std::move(pkt));
    }
}

void ReliableUdpChannel::transmitPending(const NetworkSocket& sock, const NetworkConnection& dest, float currentTimeSec) {
    constexpr float kRetransmitRtoSec = 0.085f;
    for (OutgoingPacket& pkt : pendingOut_) {
        if (pkt.acked) continue;
        const bool isRetry = (pkt.lastSentTime >= 0.0f);
        if (isRetry && (currentTimeSec - pkt.lastSentTime) < kRetransmitRtoSec) continue;

        PacketWriter pw;
        pw.writeU8(kReliableMagic);
        pw.writeU16(pkt.seq);
        pw.writeU16(remoteHighestSeq_);
        pw.writeU32(remoteAckBits_);
        pw.writeU16(pkt.msgId);
        pw.writeU8(pkt.fragIndex);
        pw.writeU8(pkt.fragTotal);
        pw.writeU16(static_cast<std::uint16_t>(pkt.payload.size()));
        for (std::uint8_t b : pkt.payload) pw.writeU8(b);

        if (sock.send(dest, pw.bytes().data(), pw.bytes().size())) {
            pkt.lastSentTime = currentTimeSec;
            ++stats_.packetsSent;
            if (isRetry) ++stats_.retransmissions;
        }
    }

    pendingOut_.erase(
        std::remove_if(pendingOut_.begin(), pendingOut_.end(), [](const OutgoingPacket& p) { return p.acked; }),
        pendingOut_.end());
}

void ReliableUdpChannel::processIncomingDatagram(const std::uint8_t* bytes, std::size_t len,
                                                 std::vector<std::vector<std::uint8_t>>& outMessages) {
    PacketReader pr(bytes, len);
    std::uint8_t magic = 0u;
    if (!pr.readU8(magic) || magic != kReliableMagic) return;

    std::uint16_t seq = 0u, ack = 0u, msgId = 0u, payLen = 0u;
    std::uint32_t ackBits = 0u;
    std::uint8_t fragIdx = 0u, fragTot = 1u;
    if (!pr.readU16(seq) || !pr.readU16(ack) || !pr.readU32(ackBits) ||
        !pr.readU16(msgId) || !pr.readU8(fragIdx) || !pr.readU8(fragTot) || !pr.readU16(payLen)) {
        return;
    }

    // 1. Mark outgoing packets acknowledged by remote peer's (ack, ackBits)
    for (OutgoingPacket& outP : pendingOut_) {
        if (outP.acked) continue;
        if (outP.seq == ack) {
            outP.acked = true;
            ++stats_.packetsAcked;
        } else if (seqGreaterThan(ack, outP.seq)) {
            const std::uint16_t diff = static_cast<std::uint16_t>(ack - outP.seq);
            if (diff >= 1u && diff <= 32u && ((ackBits >> (diff - 1u)) & 1u) != 0u) {
                outP.acked = true;
                ++stats_.packetsAcked;
            }
        }
    }

    // 2. Update local sliding-window receive history
    if (!hasRemoteSeq_) {
        remoteHighestSeq_ = seq;
        remoteAckBits_ = 0u;
        hasRemoteSeq_ = true;
    } else if (seqGreaterThan(seq, remoteHighestSeq_)) {
        const std::uint16_t shift = static_cast<std::uint16_t>(seq - remoteHighestSeq_);
        remoteAckBits_ = (shift >= 32u) ? 0u : ((remoteAckBits_ << shift) | (1u << (shift - 1u)));
        remoteHighestSeq_ = seq;
    } else if (seq != remoteHighestSeq_) {
        const std::uint16_t diff = static_cast<std::uint16_t>(remoteHighestSeq_ - seq);
        if (diff >= 1u && diff <= 32u) remoteAckBits_ |= (1u << (diff - 1u));
    }

    // 3. Extract payload & reassemble fragments if needed
    std::vector<std::uint8_t> chunk(payLen);
    for (std::uint16_t i = 0u; i < payLen; ++i) {
        if (!pr.readU8(chunk[i])) return;
    }

    if (fragTot <= 1u) {
        outMessages.push_back(std::move(chunk));
        return;
    }

    ReassemblySlot* slot = nullptr;
    for (auto& kv : reassembly_) {
        if (kv.first == msgId) { slot = &kv.second; break; }
    }
    if (slot == nullptr) {
        ReassemblySlot ns{};
        ns.fragTotal = fragTot;
        ns.parts.resize(fragTot);
        reassembly_.emplace_back(msgId, std::move(ns));
        slot = &reassembly_.back().second;
    }

    if (fragIdx < slot->parts.size() && slot->parts[fragIdx].empty()) {
        slot->parts[fragIdx] = std::move(chunk);
        ++slot->receivedCount;
        ++stats_.fragmentsReassembled;
    }
    if (slot->receivedCount == slot->fragTotal) {
        std::vector<std::uint8_t> full;
        for (const auto& part : slot->parts) full.insert(full.end(), part.begin(), part.end());
        outMessages.push_back(std::move(full));
        reassembly_.erase(
            std::remove_if(reassembly_.begin(), reassembly_.end(),
                           [msgId](const auto& kv) { return kv.first == msgId; }),
            reassembly_.end());
    }
}

PredictedKinematicState PredictedKinematicState::stepDeterministic(const PredictedKinematicState& prev,
                                                                   const PlayerInputCommand& cmd) noexcept {
    PredictedKinematicState next = prev;
    next.tick = cmd.inputTick;
    const float dashBoost = ((cmd.buttonsMask & 0x04u) != 0u) ? 2.1f : 1.0f;
    const float moveSpeed = 4.5f * dashBoost;
    const Vec3 wish{cmd.moveX * moveSpeed, 0.0f, cmd.moveZ * moveSpeed};
    next.velocity.x = lerp(prev.velocity.x, wish.x, saturate(cmd.dtSeconds * 12.0f));
    next.velocity.z = lerp(prev.velocity.z, wish.z, saturate(cmd.dtSeconds * 12.0f));
    if ((cmd.buttonsMask & 0x01u) != 0u && prev.position.y <= 0.001f) {
        next.velocity.y = 5.4f;
    }
    next.velocity.y -= 9.81f * cmd.dtSeconds;
    next.position += next.velocity * cmd.dtSeconds;
    if (next.position.y < 0.0f) {
        next.position.y = 0.0f;
        next.velocity.y = 0.0f;
    }
    return next;
}

PredictedKinematicState ClientPredictionReconciler::recordAndPredictInput(const PlayerInputCommand& cmd) {
    unackedInputs_.push_back(cmd);
    if (unackedInputs_.size() > 128u) unackedInputs_.erase(unackedInputs_.begin());
    predicted_ = PredictedKinematicState::stepDeterministic(predicted_, cmd);
    return predicted_;
}

PredictedKinematicState ClientPredictionReconciler::reconcileWithServer(const PredictedKinematicState& authState) {
    unackedInputs_.erase(
        std::remove_if(unackedInputs_.begin(), unackedInputs_.end(),
                       [&](const PlayerInputCommand& c) { return c.inputTick <= authState.tick; }),
        unackedInputs_.end());

    PredictedKinematicState replayed = authState;
    for (const PlayerInputCommand& c : unackedInputs_) {
        replayed = PredictedKinematicState::stepDeterministic(replayed, c);
    }

    if (length(replayed.position - predicted_.position) > 0.005f) {
        ++reconciliations_;
    }
    predicted_ = replayed;
    return predicted_;
}

RollbackFighterSession::RollbackFighterSession() {
    current_ = {};
    history_[0].stateBefore = current_;
}

FighterFrameState RollbackFighterSession::simulateDeterministicFrame(const FighterFrameState& prev,
                                                                     const PlayerInputCommand& p1,
                                                                     const PlayerInputCommand& p2) noexcept {
    FighterFrameState next = prev;
    next.frame = prev.frame + 1u;
    const float dt = 1.0f / 60.0f;
    next.p1Pos.x = clamp(prev.p1Pos.x + p1.moveX * 4.2f * dt, -6.0f, 6.0f);
    next.p1Pos.z = clamp(prev.p1Pos.z + p1.moveZ * 4.2f * dt, -6.0f, 6.0f);
    next.p2Pos.x = clamp(prev.p2Pos.x + p2.moveX * 4.2f * dt, -6.0f, 6.0f);
    next.p2Pos.z = clamp(prev.p2Pos.z + p2.moveZ * 4.2f * dt, -6.0f, 6.0f);

    const float dist = length(next.p1Pos - next.p2Pos);
    if ((p1.buttonsMask & 0x02u) != 0u && dist < 1.35f) {
        next.p2Hp = std::max(0, next.p2Hp - 45);
        ++next.comboCounter;
    }
    if ((p2.buttonsMask & 0x02u) != 0u && dist < 1.35f) {
        next.p1Hp = std::max(0, next.p1Hp - 45);
    }
    return next;
}

FighterFrameState RollbackFighterSession::stepLocalFrame(const PlayerInputCommand& p1LocalInput) {
    const std::size_t slot = current_.frame % kMaxRollbackFrames;
    PlayerInputCommand predictedP2 = lastKnownP2_;
    predictedP2.inputTick = current_.frame;

    history_[slot] = FrameRecord{current_, p1LocalInput, predictedP2, false};
    current_ = simulateDeterministicFrame(current_, p1LocalInput, predictedP2);
    return current_;
}

bool RollbackFighterSession::receiveRemoteInput(std::uint32_t frame, const PlayerInputCommand& actualP2Input) {
    lastKnownP2_ = actualP2Input;
    if (frame >= current_.frame || (current_.frame - frame) >= kMaxRollbackFrames) {
        return false;
    }

    FrameRecord& rec = history_[frame % kMaxRollbackFrames];
    const bool mismatch = (std::abs(rec.p2.moveX - actualP2Input.moveX) > 1.0e-4f) ||
                          (std::abs(rec.p2.moveZ - actualP2Input.moveZ) > 1.0e-4f) ||
                          (rec.p2.buttonsMask != actualP2Input.buttonsMask);
    rec.p2 = actualP2Input;
    rec.p2Confirmed = true;
    if (!mismatch) return false;

    // Instant GGPO-style Rollback & Forward Resimulation up to current_.frame!
    ++rollbackEvents_;
    FighterFrameState sim = rec.stateBefore;
    for (std::uint32_t f = frame; f < current_.frame; ++f) {
        FrameRecord& fr = history_[f % kMaxRollbackFrames];
        fr.stateBefore = sim;
        if (!fr.p2Confirmed) {
            fr.p2 = actualP2Input;
            fr.p2.inputTick = f;
        }
        sim = simulateDeterministicFrame(sim, fr.p1, fr.p2);
        ++resimulatedFrames_;
    }
    current_ = sim;
    return true;
}

void SnapshotJitterBuffer::pushSnapshot(const AnimeAvatarNetState& snap) {
    buffer_.push_back(snap);
    std::sort(buffer_.begin(), buffer_.end(),
              [](const AnimeAvatarNetState& a, const AnimeAvatarNetState& b) {
                  return a.serverTimestamp < b.serverTimestamp;
              });
    if (buffer_.size() > 32u) buffer_.erase(buffer_.begin());
}

AnimeAvatarNetState SnapshotJitterBuffer::sampleSmooth(float currentClientTimeSec) const noexcept {
    if (buffer_.empty()) return {};
    const float renderTime = currentClientTimeSec - delaySec_;
    if (renderTime <= buffer_.front().serverTimestamp) return buffer_.front();
    if (renderTime >= buffer_.back().serverTimestamp) return buffer_.back();

    for (std::size_t i = 0u; i + 1u < buffer_.size(); ++i) {
        const auto& a = buffer_[i];
        const auto& b = buffer_[i + 1u];
        if (renderTime >= a.serverTimestamp && renderTime <= b.serverTimestamp) {
            const float span = std::max(1.0e-5f, b.serverTimestamp - a.serverTimestamp);
            return AnimeAvatarNetState::interpolate(a, b, (renderTime - a.serverTimestamp) / span);
        }
    }
    return buffer_.back();
}

} // namespace sakura
