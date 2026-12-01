#include "sakura/engine/NetworkSession.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <sstream>
#include <unordered_map>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace sakura {
namespace {

#if defined(_WIN32)
using SockLen = int;
using NativeSocket = SOCKET;
constexpr NativeSocket kInvalidNativeSocket = INVALID_SOCKET;
#else
using SockLen = socklen_t;
using NativeSocket = int;
constexpr NativeSocket kInvalidNativeSocket = -1;
#endif

constexpr std::uint8_t kMagic[4] = {'S', 'K', 'N', '1'};
constexpr std::size_t kHeaderBytes = 22u;
constexpr float kRetransmitSeconds = 0.15f;
constexpr int kMaxTransmitAttempts = 8;
constexpr std::uint32_t kHistoryTicks = 64u;

enum class PacketType : std::uint8_t { Data = 0, Ack = 1 };

struct PacketHeader {
    std::uint8_t type = 0u;
    std::uint8_t lane = 0u;
    std::uint16_t sequence = 0u;
    std::uint16_t ackBase = 0u;   // highest contiguous sequence seen from the peer
    std::uint16_t fragmentIndex = 0u;
    std::uint16_t fragmentCount = 1u;
    std::uint32_t ackBits = 0u;   // bit i set => ackBase - i - 1 was received
    std::uint16_t payloadBytes = 0u;
};

void writeU16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
}

void writeU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
}

std::uint16_t readU16(const std::uint8_t*& p, const std::uint8_t* end) {
    if (p + 2 > end) return 0u;
    const std::uint16_t v = static_cast<std::uint16_t>(p[0] | (p[1] << 8));
    p += 2;
    return v;
}

std::uint32_t readU32(const std::uint8_t*& p, const std::uint8_t* end) {
    if (p + 4 > end) return 0u;
    const std::uint32_t v = static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
                            (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
    p += 4;
    return v;
}

// Sequence lives right after magic(4) + type(1) + lane(1).
std::uint16_t sequenceOf(const std::vector<std::uint8_t>& datagram) {
    if (datagram.size() < 8u) return 0u;
    return static_cast<std::uint16_t>(datagram[6] | (datagram[7] << 8));
}

} // namespace

// ---------------------------------------------------------------------------
// RudpSession
// ---------------------------------------------------------------------------
struct RudpSession::Impl {
    struct OutgoingFragment {
        std::vector<std::uint8_t> datagram;
        float sentAtSeconds = 0.0f;
        float elapsed = 0.0f;
        int attempts = 1;
        bool acked = false;
    };
    struct FragmentAssembly {
        std::vector<std::vector<std::uint8_t>> parts;
        std::size_t received = 0u;
        float age = 0.0f;
    };
    struct PendingMessage {
        std::uint16_t group;      // fragments of one message share a group id
        NetLane lane;
        std::vector<std::uint8_t> payload;
    };

#if defined(_WIN32)
    using SocketHandle = SOCKET;
    static constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
    using SocketHandle = int;
    static constexpr SocketHandle kInvalidSocket = -1;
#endif

    SocketHandle socket = kInvalidSocket;
    sockaddr_in peerAddr{};
    bool hasPeer = false;

    std::uint16_t nextSequence = 0u;   // per fragment, drives acks/retransmits
    std::uint16_t nextGroupId = 0u;    // per message, drives reassembly and ordering
    std::uint16_t peerAckBase = 0u;   // what the peer told us about our stream
    std::uint32_t peerAckBits = 0u;
    bool peerAckKnown = false;
    std::uint16_t localAckBase = 0u;  // what we tell the peer about its stream
    std::uint32_t localAckBits = 0u;
    bool localAckKnown = false;

    std::deque<OutgoingFragment> outgoing;
    std::map<std::uint16_t, FragmentAssembly> assemblies;
    std::deque<NetMessage> received;
    // Reliable delivery is ordered per lane: hold ready messages until the gap fills.
    std::map<std::uint16_t, PendingMessage> reliablePending;
    std::uint16_t nextDeliverGroup = 0u;
    bool deliverInitialised = false;
    float clockSeconds = 0.0f;
};

RudpSession::RudpSession() : impl_(std::make_unique<Impl>()) {}

RudpSession::~RudpSession() { close(); }

bool RudpSession::open(std::uint16_t port) {
    close();
#if defined(_WIN32)
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
#endif
    impl_->socket = static_cast<NativeSocket>(::socket(AF_INET, SOCK_DGRAM, 0));
    if (impl_->socket == kInvalidNativeSocket) return false;
    int reuse = 1;
#if defined(_WIN32)
    ::setsockopt(impl_->socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    u_long nonBlocking = 1;
    ::ioctlsocket(impl_->socket, FIONBIO, &nonBlocking);
#else
    ::setsockopt(impl_->socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    const int flags = ::fcntl(impl_->socket, F_GETFL, 0);
    if (flags >= 0) ::fcntl(impl_->socket, F_SETFL, flags | O_NONBLOCK);
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (::bind(impl_->socket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        close();
        return false;
    }
    return true;
}

void RudpSession::close() {
    if (impl_->socket != kInvalidNativeSocket) {
#if defined(_WIN32)
        ::closesocket(impl_->socket);
#else
        ::close(impl_->socket);
#endif
        impl_->socket = kInvalidNativeSocket;
    }
    impl_->outgoing.clear();
    impl_->assemblies.clear();
    impl_->received.clear();
    impl_->reliablePending.clear();
}

bool RudpSession::isOpen() const noexcept { return impl_->socket != kInvalidNativeSocket; }

std::uint16_t RudpSession::localPort() const noexcept {
    if (impl_->socket == kInvalidNativeSocket) return 0u;
    sockaddr_in addr{};
    SockLen len = sizeof(addr);
    if (::getsockname(impl_->socket, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return 0u;
    return ntohs(addr.sin_port);
}

void RudpSession::connect(const NetAddress& peer) {
    peer_ = peer;
    impl_->peerAddr = sockaddr_in{};
    impl_->peerAddr.sin_family = AF_INET;
    impl_->peerAddr.sin_port = htons(peer.port);
    ::inet_pton(AF_INET, peer.host.c_str(), &impl_->peerAddr.sin_addr);
    impl_->hasPeer = true;
}

bool RudpSession::send(const std::vector<std::uint8_t>& payload, NetLane lane) {
    if (!isOpen() || !impl_->hasPeer) return false;
    if (payload.size() > kMaxMessageBytes) return false;

    const std::size_t fragmentCount =
        std::max<std::size_t>(1u, (payload.size() + kMaxFragmentPayload - 1u) / kMaxFragmentPayload);
    // One group id per message: fragments share it so reassembly and ordered release are
    // keyed by message, while the per-fragment sequence still drives acks and retransmits.
    const std::uint16_t group = impl_->nextGroupId++;
    for (std::size_t fragment = 0; fragment < fragmentCount; ++fragment) {
        const std::size_t offset = fragment * kMaxFragmentPayload;
        const std::size_t take = std::min(kMaxFragmentPayload, payload.size() - offset);

        std::vector<std::uint8_t> datagram;
        datagram.reserve(kHeaderBytes + take);
        datagram.insert(datagram.end(), kMagic, kMagic + 4);
        datagram.push_back(static_cast<std::uint8_t>(PacketType::Data));
        datagram.push_back(static_cast<std::uint8_t>(lane));
        writeU16(datagram, impl_->nextSequence);
        // Ack piggyback: every outgoing packet tells the peer what we have received.
        writeU16(datagram, impl_->localAckKnown ? impl_->localAckBase : 0u);
        writeU32(datagram, impl_->localAckBits);
        writeU16(datagram, static_cast<std::uint16_t>(fragment));
        writeU16(datagram, static_cast<std::uint16_t>(fragmentCount));
        writeU16(datagram, group);
        writeU16(datagram, static_cast<std::uint16_t>(take));
        datagram.insert(datagram.end(), payload.begin() + static_cast<std::ptrdiff_t>(offset),
                        payload.begin() + static_cast<std::ptrdiff_t>(offset + take));

        Impl::OutgoingFragment record{};
        record.datagram = std::move(datagram);
        record.sentAtSeconds = impl_->clockSeconds;
        record.elapsed = 0.0f;
        record.attempts = 1;
        if (lane == NetLane::Unreliable) {
            // Fire and forget: push it straight onto the wire, never retain it.
            ::sendto(impl_->socket, reinterpret_cast<const char*>(record.datagram.data()),
                     static_cast<int>(record.datagram.size()), 0,
                     reinterpret_cast<const sockaddr*>(&impl_->peerAddr), sizeof(impl_->peerAddr));
            stats_.packetsSent++;
            stats_.bytesSent += record.datagram.size();
        } else {
            impl_->outgoing.push_back(std::move(record));
        }
        ++impl_->nextSequence;
    }
    return true;
}

void RudpSession::update(float deltaSeconds) {
    if (!isOpen()) return;
    impl_->clockSeconds += deltaSeconds;
    bool sentThisFrame = false;
    bool receivedDataThisFrame = false;

    // 1. Flush and retransmit reliable fragments.
    for (auto it = impl_->outgoing.begin(); it != impl_->outgoing.end();) {
        bool erase = false;
        if (it->acked) {
            erase = true;
        } else if (it->attempts == 1 || it->elapsed >= kRetransmitSeconds) {
            if (it->attempts > 1) stats_.retransmits++;
            ::sendto(impl_->socket, reinterpret_cast<const char*>(it->datagram.data()),
                     static_cast<int>(it->datagram.size()), 0,
                     reinterpret_cast<const sockaddr*>(&impl_->peerAddr), sizeof(impl_->peerAddr));
            stats_.packetsSent++;
            stats_.bytesSent += it->datagram.size();
            it->elapsed = 0.0f;
            it->sentAtSeconds = impl_->clockSeconds;
            ++it->attempts;
            sentThisFrame = true;
            if (it->attempts > kMaxTransmitAttempts) {
                stats_.packetsLost++;
                erase = true;
            }
        } else {
            it->elapsed += deltaSeconds;
        }
        if (erase) {
            it = impl_->outgoing.erase(it);
        } else {
            ++it;
        }
    }
    for (auto& assembly : impl_->assemblies) assembly.second.age += deltaSeconds;
    for (auto it = impl_->assemblies.begin(); it != impl_->assemblies.end();) {
        it = (it->second.age > 10.0f) ? impl_->assemblies.erase(it) : std::next(it);
    }

    // 2. Drain the socket.
    std::array<std::uint8_t, 2048> buffer{};
    while (true) {
        sockaddr_in from{};
        SockLen fromLen = sizeof(from);
        const int received = static_cast<int>(::recvfrom(
            impl_->socket, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0,
            reinterpret_cast<sockaddr*>(&from), &fromLen));
        if (received <= 0) break;
        if (received < static_cast<int>(kHeaderBytes)) continue;
        if (std::memcmp(buffer.data(), kMagic, 4) != 0) continue;
        stats_.packetsReceived++;
        stats_.bytesReceived += static_cast<std::uint64_t>(received);

        const std::uint8_t* p = buffer.data() + 4;
        const std::uint8_t* end = buffer.data() + received;
        const auto type = static_cast<PacketType>(*p++);
        const auto lane = static_cast<NetLane>(*p++);
        const std::uint16_t sequence = readU16(p, end);
        const std::uint16_t ackBase = readU16(p, end);
        const std::uint32_t ackBits = readU32(p, end);
        const std::uint16_t fragmentIndex = readU16(p, end);
        const std::uint16_t fragmentCount = readU16(p, end);
        const std::uint16_t group = readU16(p, end);
        const std::uint16_t payloadBytes = readU16(p, end);

        // Record the peer's sequence in our own ack window so the reply/next packet acks it.
        if (type == PacketType::Data) {
            receivedDataThisFrame = true;
            if (!impl_->localAckKnown) {
                impl_->localAckBase = sequence;
                impl_->localAckKnown = true;
            } else {
                const std::int16_t delta = static_cast<std::int16_t>(sequence - impl_->localAckBase);
                if (delta > 0) {
                    if (delta >= 32) {
                        impl_->localAckBits = (delta == 32) ? 1u : 0u;
                    } else {
                        impl_->localAckBits = (impl_->localAckBits << delta) | (1u << (delta - 1));
                    }
                    impl_->localAckBase = sequence;
                } else if (delta < 0 && delta >= -32) {
                    impl_->localAckBits |= (1u << (-delta - 1));
                }
                // delta == 0 is a duplicate of the highest contiguous packet: nothing to add.
            }
        }

        // Process the peer's ack view of our stream.
        if (sequence != 0u || type == PacketType::Ack) {
            if (!impl_->peerAckKnown || static_cast<std::int16_t>(ackBase - impl_->peerAckBase) > 0) {
                impl_->peerAckBase = ackBase;
                impl_->peerAckKnown = true;
            }
            impl_->peerAckBits = ackBits;
            // Mark our reliable fragments acked: sequence <= ackBase is covered, older
            // holes are covered when their bit is set in the 32-packet window.
            for (auto& fragment : impl_->outgoing) {
                const std::uint16_t seq = sequenceOf(fragment.datagram);
                const std::int16_t delta = static_cast<std::int16_t>(ackBase - seq);
                bool covered = false;
                if (delta == 0) {
                    covered = true;
                } else if (delta > 0 && delta <= 32) {
                    covered = (ackBits & (1u << (delta - 1))) != 0u;
                }
                if (covered && !fragment.acked) {
                    fragment.acked = true;
                    // RTT/jitter come from the last transmission of the acked fragment.
                    const float sampleMs = (impl_->clockSeconds - fragment.sentAtSeconds) * 1000.0f;
                    if (stats_.roundTripMs <= 0.0f) {
                        stats_.roundTripMs = sampleMs;
                    } else {
                        const float deviation = std::abs(sampleMs - stats_.roundTripMs);
                        stats_.jitterMs = static_cast<std::uint32_t>(0.75f * static_cast<float>(stats_.jitterMs) +
                                                                     0.25f * deviation);
                        stats_.roundTripMs = 0.8f * stats_.roundTripMs + 0.2f * sampleMs;
                    }
                }
            }
        }

        if (type != PacketType::Data) continue;
        if (payloadBytes > received) continue;
        const std::size_t fragmentPayloadBytes =
            std::min<std::size_t>(payloadBytes, static_cast<std::size_t>(end - p));

        // A retransmitted fragment of an already-delivered message is a duplicate, not new data.
        const bool alreadyDelivered = lane == NetLane::Reliable && impl_->deliverInitialised &&
                                      static_cast<std::int16_t>(group - impl_->nextDeliverGroup) < 0;
        if (alreadyDelivered) {
            stats_.duplicates++;
            continue;
        }

        if (fragmentCount <= 1u) {
            NetMessage message{};
            message.lane = lane;
            message.payload.assign(p, p + fragmentPayloadBytes);
            if (lane == NetLane::Reliable) {
                impl_->reliablePending.emplace(group, Impl::PendingMessage{group, lane, message.payload});
            } else {
                impl_->received.push_back(std::move(message));
            }
        } else {
            auto& assembly = impl_->assemblies[group];
            if (assembly.parts.empty()) assembly.parts.resize(fragmentCount);
            if (fragmentIndex < fragmentCount) {
                if (assembly.parts[fragmentIndex].empty()) {
                    assembly.parts[fragmentIndex].assign(p, p + fragmentPayloadBytes);
                    ++assembly.received;
                } else {
                    stats_.duplicates++;
                }
                if (assembly.received == fragmentCount) {
                    NetMessage message{};
                    message.lane = lane;
                    for (const auto& part : assembly.parts) {
                        message.payload.insert(message.payload.end(), part.begin(), part.end());
                    }
                    stats_.fragmentsReassembled++;
                    if (lane == NetLane::Reliable) {
                        impl_->reliablePending.emplace(group, Impl::PendingMessage{group, lane, message.payload});
                    } else {
                        impl_->received.push_back(std::move(message));
                    }
                    impl_->assemblies.erase(group);
                }
            }
        }
    }

    // 2b. A peer that only listens (a server pushing snapshots, a client sending input) still
    // needs its acks delivered; piggybacking alone would leave the sender retransmitting.
    if (receivedDataThisFrame && !sentThisFrame) {
        std::vector<std::uint8_t> ack;
        ack.reserve(kHeaderBytes);
        ack.insert(ack.end(), kMagic, kMagic + 4);
        ack.push_back(static_cast<std::uint8_t>(PacketType::Ack));
        ack.push_back(static_cast<std::uint8_t>(NetLane::Reliable));
        writeU16(ack, impl_->nextSequence);
        writeU16(ack, impl_->localAckBase);
        writeU32(ack, impl_->localAckBits);
        writeU16(ack, 0u); // fragment index
        writeU16(ack, 0u); // fragment count
        writeU16(ack, 0u); // group
        writeU16(ack, 0u); // payload bytes
        ::sendto(impl_->socket, reinterpret_cast<const char*>(ack.data()), static_cast<int>(ack.size()), 0,
                 reinterpret_cast<const sockaddr*>(&impl_->peerAddr), sizeof(impl_->peerAddr));
        stats_.packetsSent++;
        stats_.bytesSent += ack.size();
    }

    // 3. Release reliable messages in sequence order (no gaps).
    if (!impl_->reliablePending.empty()) {
        if (!impl_->deliverInitialised) {
            impl_->nextDeliverGroup = impl_->reliablePending.begin()->first;
            impl_->deliverInitialised = true;
        }
        auto it = impl_->reliablePending.find(impl_->nextDeliverGroup);
        while (it != impl_->reliablePending.end()) {
            NetMessage message{};
            message.lane = it->second.lane;
            message.payload = std::move(it->second.payload);
            impl_->received.push_back(std::move(message));
            impl_->reliablePending.erase(it);
            ++impl_->nextDeliverGroup;
            it = impl_->reliablePending.find(impl_->nextDeliverGroup);
        }
    }
}

std::vector<NetMessage> RudpSession::drain() {
    std::vector<NetMessage> out;
    out.reserve(impl_->received.size());
    while (!impl_->received.empty()) {
        out.push_back(std::move(impl_->received.front()));
        impl_->received.pop_front();
    }
    return out;
}

std::string RudpSession::report() const {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(1);
    out << "udp " << localPort() << " -> " << peer_.toString() << " | tx " << stats_.packetsSent << " rx "
        << stats_.packetsReceived << " lost " << stats_.packetsLost << " dup " << stats_.duplicates
        << " resend " << stats_.retransmits << " | " << (stats_.bytesSent / 1024u) << " KiB out, "
        << (stats_.bytesReceived / 1024u) << " KiB in";
    return out.str();
}

// ---------------------------------------------------------------------------
// Snapshot replication
// ---------------------------------------------------------------------------
bool EntitySnapshot::nearlyEquals(const EntitySnapshot& other, float positionEpsilon) const {
    if (id != other.id || health != other.health || flags != other.flags) return false;
    if (std::abs(yawRadians - other.yawRadians) > 0.01f) return false;
    return std::abs(position.x - other.position.x) <= positionEpsilon &&
           std::abs(position.y - other.position.y) <= positionEpsilon &&
           std::abs(position.z - other.position.z) <= positionEpsilon;
}

SnapshotReplicator::SnapshotReplicator(ReplicationSettings settings) : settings_(settings) {}

void SnapshotReplicator::beginTick(std::uint32_t tick) {
    currentTick_ = tick;
    staging_.clear();
}

void SnapshotReplicator::record(const EntitySnapshot& snapshot) { staging_[snapshot.id] = snapshot; }

void SnapshotReplicator::endTick() {
    if (currentTick_ == 0u) return;
    history_[currentTick_] = staging_;
    // Keep a bounded baseline ring so clients can delta against recent ticks.
    while (history_.size() > kHistoryTicks) history_.erase(history_.begin());
    retainedTicks_ = static_cast<std::uint32_t>(history_.size());
}

std::uint32_t SnapshotReplicator::oldestRetainedTick() const noexcept {
    return history_.empty() ? 0u : history_.begin()->first;
}

const std::map<std::uint32_t, EntitySnapshot>& SnapshotReplicator::snapshotAt(std::uint32_t tick) const {
    static const std::map<std::uint32_t, EntitySnapshot> kEmpty;
    const auto it = history_.find(tick);
    return (it == history_.end()) ? kEmpty : it->second;
}

std::uint32_t SnapshotReplicator::cellOf(Vec3 worldPosition, int axis) const noexcept {
    const float cell = std::max(1.0f, settings_.cellSizeMeters);
    const float value = (axis == 0) ? worldPosition.x : (axis == 1 ? worldPosition.y : worldPosition.z);
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(value / cell)) + 100000);
}

std::vector<std::uint8_t> SnapshotReplicator::encodeDelta(std::uint32_t baselineTick, Vec3 viewerPos,
                                                          ReplicationStats* outStats) const {
    std::vector<std::uint8_t> out;
    ReplicationStats stats{};
    const auto currentIt = history_.find(currentTick_);
    if (currentIt == history_.end()) {
        if (outStats != nullptr) *outStats = stats;
        return out;
    }
    const bool hasBaseline = baselineTick != 0u && history_.find(baselineTick) != history_.end();
    const std::map<std::uint32_t, EntitySnapshot>& baseline =
        hasBaseline ? history_.at(baselineTick) : std::map<std::uint32_t, EntitySnapshot>{};

    struct Entry {
        const EntitySnapshot* snapshot;
        bool changed;
    };
    std::vector<Entry> toSend;
    for (const auto& [id, snapshot] : currentIt->second) {
        stats.entitiesConsidered++;
        if (settings_.interestRadiusMeters > 0.0f) {
            const float dx = snapshot.position.x - viewerPos.x;
            const float dy = snapshot.position.y - viewerPos.y;
            const float dz = snapshot.position.z - viewerPos.z;
            if (std::sqrt(dx * dx + dy * dy + dz * dz) > settings_.interestRadiusMeters) continue;
        }
        stats.entitiesRelevant++;
        const auto baseIt = baseline.find(id);
        const bool changed = (baseIt == baseline.end()) || !baseIt->second.nearlyEquals(snapshot);
        if (changed) stats.entitiesChanged++;
        // With a valid baseline, unchanged entities cost nothing: the client already holds them
        // and interpolates from its own copy. Without a baseline everything must be sent.
        if (hasBaseline && !changed) continue;
        toSend.push_back(Entry{&snapshot, changed});
    }

    // Header: magic, current tick, baseline tick, entry count.
    out.insert(out.end(), {'S', 'K', 'R', 'P'});
    const auto pushU32 = [&out](std::uint32_t value) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
    };
    pushU32(currentTick_);
    pushU32(hasBaseline ? baselineTick : 0u);
    pushU32(static_cast<std::uint32_t>(toSend.size()));
    for (const Entry& entry : toSend) {
        pushU32(entry.snapshot->id);
        pushU32(static_cast<std::uint32_t>(entry.changed ? 1 : 0));
        if (!entry.changed) continue; // "unchanged" markers let the client keep its prediction
        const auto pushFloat = [&out](float value) {
            std::uint32_t bits = 0u;
            std::memcpy(&bits, &value, sizeof(bits));
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((bits >> (i * 8)) & 0xFFu));
        };
        pushFloat(entry.snapshot->position.x);
        pushFloat(entry.snapshot->position.y);
        pushFloat(entry.snapshot->position.z);
        pushFloat(entry.snapshot->yawRadians);
        pushU32(static_cast<std::uint32_t>(entry.snapshot->health));
        out.push_back(static_cast<std::uint8_t>(entry.snapshot->flags & 0xFFu));
        out.push_back(static_cast<std::uint8_t>((entry.snapshot->flags >> 8) & 0xFFu));
    }
    stats.bytesWritten = static_cast<std::uint32_t>(out.size());
    if (outStats != nullptr) *outStats = stats;
    return out;
}

std::vector<std::uint32_t> SnapshotReplicator::applyDelta(const std::vector<std::uint8_t>& delta,
                                                          std::map<std::uint32_t, EntitySnapshot>& entities) const {
    std::vector<std::uint32_t> touched;
    if (delta.size() < 16u || delta[0] != 'S' || delta[1] != 'K' || delta[2] != 'R' || delta[3] != 'P') {
        return touched;
    }
    const std::uint8_t* p = delta.data() + 4;
    const std::uint8_t* end = delta.data() + delta.size();
    const auto readU32 = [&p, end]() -> std::uint32_t {
        if (p + 4 > end) return 0u;
        const std::uint32_t v = static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
                                (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
        p += 4;
        return v;
    };
    (void)readU32(); // current tick
    (void)readU32(); // baseline tick
    const std::uint32_t count = readU32();
    for (std::uint32_t i = 0; i < count && p < end; ++i) {
        const std::uint32_t id = readU32();
        const std::uint32_t changed = readU32();
        if (changed == 0u) continue;
        if (p + 18 > end) break;
        const auto readFloat = [&p]() -> float {
            const std::uint32_t bits = static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
                                       (static_cast<std::uint32_t>(p[2]) << 16) |
                                       (static_cast<std::uint32_t>(p[3]) << 24);
            p += 4;
            float value = 0.0f;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        };
        EntitySnapshot snapshot{};
        snapshot.id = id;
        snapshot.position = Vec3{readFloat(), readFloat(), readFloat()};
        snapshot.yawRadians = readFloat();
        snapshot.health = static_cast<std::int32_t>(readU32());
        snapshot.flags = static_cast<std::uint16_t>(p[0] | (p[1] << 8));
        p += 2;
        entities[id] = snapshot;
        touched.push_back(id);
    }
    return touched;
}

} // namespace sakura
