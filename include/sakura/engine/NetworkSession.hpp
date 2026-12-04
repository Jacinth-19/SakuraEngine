// SakuraEngine -- real-time networking: a reliable UDP channel plus snapshot replication.
//
// Why a hand-rolled protocol instead of ENet: the engine's dependency surface is deliberately
// small (see the v0.10 pruning note), and what a co-op action game needs is narrow -- reliable
// ordered delivery per channel on top of UDP, fragmentation for the rare large message, and
// delta snapshots with interest filtering. Both halves are deterministic and testable on
// loopback, so what ships is exercised rather than compiled-only.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura {

struct NetAddress {
    std::string host = "127.0.0.1";
    std::uint16_t port = 0u;

    std::string toString() const { return host + ":" + std::to_string(port); }
    bool operator==(const NetAddress& other) const { return port == other.port && host == other.host; }
};

enum class NetLane : std::uint8_t {
    Reliable = 0,    // ordered, retransmitted (dialogue, inventory, spawns)
    Unreliable = 1,  // fire-and-forget (snapshots, voice frames)
};

struct NetMessage {
    NetLane lane = NetLane::Reliable;
    std::vector<std::uint8_t> payload;
};

struct NetChannelStats {
    std::uint64_t packetsSent = 0u;
    std::uint64_t packetsReceived = 0u;
    std::uint64_t packetsLost = 0u;      // holes in the received sequence window
    std::uint64_t bytesSent = 0u;
    std::uint64_t bytesReceived = 0u;
    std::uint64_t retransmits = 0u;
    std::uint64_t duplicates = 0u;
    std::uint64_t fragmentsReassembled = 0u;
    float roundTripMs = 0.0f;            // last measured RTT (ack of a reliable packet)
    std::uint32_t jitterMs = 0u;
};

// A socket-owning, session-level channel: lanes, fragmentation, retransmit timers, ordered
// release and RTT measurement. `Networking.hpp` keeps the packet-level ReliableUdpChannel,
// which only produces/consumes datagrams and leaves the socket to the caller; this one owns
// the socket so a match session can be set up and torn down in one call.
class RudpSession {
public:
    // Largest payload carried by a single datagram (fragments split anything bigger).
    static constexpr std::size_t kMaxFragmentPayload = 1024u;
    // Datagram above this size is almost certainly a PMTU loss; guard the sender.
    static constexpr std::size_t kMaxMessageBytes = 64u * 1024u;

    RudpSession();
    ~RudpSession();

    RudpSession(const RudpSession&) = delete;
    RudpSession& operator=(const RudpSession&) = delete;

    // Binds 0.0.0.0:<port>; port 0 lets the OS choose (query localPort() afterwards).
    bool open(std::uint16_t port = 0u);
    void close();
    bool isOpen() const noexcept;
    std::uint16_t localPort() const noexcept;

    void connect(const NetAddress& peer);
    const NetAddress& peer() const noexcept { return peer_; }

    // Queues a message. Returns false when the channel is closed or the message is oversized.
    bool send(const std::vector<std::uint8_t>& payload, NetLane lane = NetLane::Reliable);

    // Pumps the socket: reads datagrams, assembles fragments, sends acks, retransmits unacked
    // reliable fragments. Call once per frame (or faster) with the frame delta.
    void update(float deltaSeconds);

    // Moves every fully delivered message out of the receive queue (delivery order per lane).
    std::vector<NetMessage> drain();

    const NetChannelStats& stats() const noexcept { return stats_; }
    std::string report() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    NetChannelStats stats_{};
    NetAddress peer_{};
};

// ---------------------------------------------------------------------------
// Snapshot replication (entity state, delta-encoded against a baseline tick)
// ---------------------------------------------------------------------------
struct EntitySnapshot {
    std::uint32_t id = 0u;
    Vec3 position{};
    float yawRadians = 0.0f;
    std::int32_t health = 0;
    std::uint16_t flags = 0u; // bitfield: animation state, stance, downed, ...

    bool nearlyEquals(const EntitySnapshot& other, float positionEpsilon = 0.01f) const;
};

struct ReplicationSettings {
    float interestRadiusMeters = 80.0f; // 0 disables interest filtering (send everything)
    float cellSizeMeters = 20.0f;
};

struct ReplicationStats {
    std::uint32_t entitiesConsidered = 0u;
    std::uint32_t entitiesRelevant = 0u;
    std::uint32_t entitiesChanged = 0u;
    std::uint32_t bytesWritten = 0u;
};

class SnapshotReplicator {
public:
    explicit SnapshotReplicator(ReplicationSettings settings = {});

    void setSettings(const ReplicationSettings& settings) { settings_ = settings; }

    // Records an authoritative snapshot for `tick` (1-based; tick 0 means "no baseline").
    void beginTick(std::uint32_t tick);
    void record(const EntitySnapshot& snapshot);
    void endTick();

    // Encodes every entity that changed since `baselineTick` (or all of them when the baseline
    // is unknown/too old) that lies within `viewerPos`'s interest radius.
    std::vector<std::uint8_t> encodeDelta(std::uint32_t baselineTick, Vec3 viewerPos,
                                          ReplicationStats* outStats = nullptr) const;

    // Applies an encoded delta onto `entities` (id -> snapshot). Returns the ids touched.
    std::vector<std::uint32_t> applyDelta(const std::vector<std::uint8_t>& delta,
                                          std::map<std::uint32_t, EntitySnapshot>& entities) const;

    std::uint32_t currentTick() const noexcept { return currentTick_; }
    std::uint32_t oldestRetainedTick() const noexcept;
    const std::map<std::uint32_t, EntitySnapshot>& snapshotAt(std::uint32_t tick) const;

private:
    ReplicationSettings settings_;
    std::uint32_t currentTick_ = 0u;
    std::uint32_t retainedTicks_ = 0u; // how many ticks of baselines are kept
    std::map<std::uint32_t, std::map<std::uint32_t, EntitySnapshot>> history_;
    std::map<std::uint32_t, EntitySnapshot> staging_;
    std::uint32_t cellOf(Vec3 worldPosition, int axis) const noexcept;
};

} // namespace sakura
