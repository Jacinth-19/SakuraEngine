#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/engine/ECSAnimation.hpp"

namespace sakura {

#if defined(_WIN32)
using SocketHandle = std::uintptr_t;
inline constexpr SocketHandle kInvalidHandle = ~static_cast<SocketHandle>(0);
#else
using SocketHandle = int;
inline constexpr SocketHandle kInvalidHandle = -1;
#endif


// Port of Wicked Engine's wi::network::Socket & Connection (real POSIX non-blocking UDP)
struct NetworkConnection {
    std::array<std::uint8_t, 4> ipAddress{{127u, 0u, 0u, 1u}};
    std::uint16_t port = 17777u;
};

class NetworkSocket {
public:
    NetworkSocket() = default;
    ~NetworkSocket();

    NetworkSocket(const NetworkSocket&) = delete;
    NetworkSocket& operator=(const NetworkSocket&) = delete;
    NetworkSocket(NetworkSocket&& other) noexcept;
    NetworkSocket& operator=(NetworkSocket&& other) noexcept;

    bool create();
    bool listenPort(std::uint16_t port);
    bool canReceive(long timeoutMicroseconds = 0) const;
    bool send(const NetworkConnection& dest, const void* data, std::size_t size) const;
    int receive(NetworkConnection& outSender, void* buffer, std::size_t maxBytes) const;
    void close();

    bool isValid() const noexcept { return fd_ != kInvalidHandle; }
    std::uint16_t boundPort() const noexcept { return boundPort_; }

private:
    // A socket is an int on POSIX and a pointer-sized SOCKET on Windows, so the member cannot be an
    // int: truncating a 64-bit handle is the classic way a Windows port "works" for four connections.
    SocketHandle fd_ = kInvalidHandle;
    std::uint16_t boundPort_ = 0u;
};

// Binary Bitstream Serializer for Multiplayer Replication
class PacketWriter {
public:
    void writeU8(std::uint8_t v);
    void writeU16(std::uint16_t v);
    void writeU32(std::uint32_t v);
    void writeFloat(float v);
    void writeVec3(Vec3 v);
    void writeQuat(Quat q);
    void writeString(const std::string& s);

    const std::vector<std::uint8_t>& bytes() const noexcept { return buf_; }
    void clear() { buf_.clear(); }

private:
    std::vector<std::uint8_t> buf_;
};

class PacketReader {
public:
    PacketReader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

    bool readU8(std::uint8_t& out);
    bool readU16(std::uint16_t& out);
    bool readU32(std::uint32_t& out);
    bool readFloat(float& out);
    bool readVec3(Vec3& out);
    bool readQuat(Quat& out);
    bool readString(std::string& out);
    bool ok() const noexcept { return valid_; }

private:
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0u;
    std::size_t pos_ = 0u;
    bool valid_ = true;
};

// Replicated Anime Avatar Snapshot (Transform + VRM Expressions + Animation Timer)
struct AnimeAvatarNetState {
    Entity entityId = 1u;
    std::uint32_t sequence = 0u;
    float serverTimestamp = 0.0f;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::identity();
    float happyWeight = 0.0f;
    float blinkWeight = 0.0f;
    float mouthAaWeight = 0.0f;
    float animTimer = 0.0f;

    static AnimeAvatarNetState interpolate(const AnimeAvatarNetState& a, const AnimeAvatarNetState& b, float t) noexcept;
};

struct NetworkTelemetry {
    bool serverOnline = false;
    bool clientConnected = false;
    std::uint16_t port = 0u;
    std::uint32_t packetsSent = 0u;
    std::uint32_t packetsReceived = 0u;
    std::uint32_t bytesSent = 0u;
    std::uint32_t bytesReceived = 0u;
    float rttMilliseconds = 0.45f;
    std::vector<std::string> recentRpcLog;
};

// Walnut/Wicked Loopback + Real UDP Multiplayer Replication Session
class MultiplayerSession {
public:
    bool startLocalHostAndClient(std::uint16_t preferredPort = 0u); // 0 = OS ephemeral port on 127.0.0.1
    void stop();

    void broadcastAvatarState(const AnimeAvatarNetState& state);
    void sendRpcEvent(const std::string& rpcText);
    void pumpNetwork(float dt);

    const AnimeAvatarNetState& latestReplicatedState() const noexcept { return clientInterpolated_; }
    const NetworkTelemetry& telemetry() const noexcept { return stats_; }

private:
    NetworkSocket serverSock_;
    NetworkSocket clientSock_;
    NetworkConnection serverEndpoint_{};
    NetworkConnection clientEndpoint_{};

    std::uint32_t seq_ = 1u;
    float sessionTime_ = 0.0f;
    AnimeAvatarNetState prevSnapshot_{};
    AnimeAvatarNetState currSnapshot_{};
    AnimeAvatarNetState clientInterpolated_{};
    NetworkTelemetry stats_{};
};

// ============================================================================
// Phase-4 Production Multiplayer Netcode:
//   1. Reliable / Fragmented Sliding-Window UDP Channel (32-packet ACK bitmask)
//   2. Client-Side Prediction + Authoritative Server Reconciliation
//   3. GGPO-Style Rollback & Deterministic Frame Resimulation (Anime Fighters!)
//   4. Snapshot Jitter Buffer Interpolation
// ============================================================================
struct ReliableChannelStats {
    std::uint32_t packetsSent{0};
    std::uint32_t packetsAcked{0};
    std::uint32_t retransmissions{0};
    std::uint32_t fragmentsReassembled{0};
};

class ReliableUdpChannel {
public:
    static constexpr std::size_t kMaxFragmentPayload = 900u;

    void queueReliableMessage(const std::vector<std::uint8_t>& payload, float currentTimeSec);
    void transmitPending(const NetworkSocket& sock, const NetworkConnection& dest, float currentTimeSec);
    // Feeds raw UDP datagram; populates outMessages whenever complete/reassembled reliable messages arrive
    void processIncomingDatagram(const std::uint8_t* bytes, std::size_t len,
                                 std::vector<std::vector<std::uint8_t>>& outMessages);

    ReliableChannelStats stats() const noexcept { return stats_; }
    std::uint16_t remoteAckSequence() const noexcept { return remoteHighestSeq_; }

private:
    struct OutgoingPacket {
        std::uint16_t seq{0};
        std::uint16_t msgId{0};
        std::uint8_t fragIndex{0};
        std::uint8_t fragTotal{1};
        float lastSentTime{-10.0f};
        bool acked{false};
        std::vector<std::uint8_t> payload;
    };
    struct ReassemblySlot {
        std::uint8_t fragTotal{0};
        std::uint8_t receivedCount{0};
        std::vector<std::vector<std::uint8_t>> parts;
    };

    std::uint16_t nextSeq_{1};
    std::uint16_t nextMsgId_{1};
    std::uint16_t remoteHighestSeq_{0};
    std::uint32_t remoteAckBits_{0};
    bool hasRemoteSeq_{false};

    std::vector<OutgoingPacket> pendingOut_;
    std::vector<std::pair<std::uint16_t, ReassemblySlot>> reassembly_;
    ReliableChannelStats stats_{};
};

struct PlayerInputCommand {
    std::uint32_t inputTick{0};
    float moveX{0.0f};
    float moveZ{0.0f};
    std::uint8_t buttonsMask{0}; // bit0=Jump, bit1=Slash, bit2=Dash
    float dtSeconds{1.0f / 60.0f};
};

struct PredictedKinematicState {
    std::uint32_t tick{0};
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};

    static PredictedKinematicState stepDeterministic(const PredictedKinematicState& prev,
                                                     const PlayerInputCommand& cmd) noexcept;
};

class ClientPredictionReconciler {
public:
    PredictedKinematicState recordAndPredictInput(const PlayerInputCommand& cmd);
    // Reconciles against authoritative server snapshot & replays unacknowledged inputs!
    PredictedKinematicState reconcileWithServer(const PredictedKinematicState& authoritativeServerState);

    const PredictedKinematicState& currentState() const noexcept { return predicted_; }
    std::uint32_t reconciliationCount() const noexcept { return reconciliations_; }
    std::size_t pendingUnackedInputs() const noexcept { return unackedInputs_.size(); }

private:
    PredictedKinematicState predicted_{};
    std::vector<PlayerInputCommand> unackedInputs_;
    std::uint32_t reconciliations_{0};
};

struct FighterFrameState {
    std::uint32_t frame{0};
    Vec3 p1Pos{-1.0f, 0.0f, 0.0f};
    Vec3 p2Pos{ 1.0f, 0.0f, 0.0f};
    int p1Hp{1000};
    int p2Hp{1000};
    int comboCounter{0};
};

class RollbackFighterSession {
public:
    static constexpr std::size_t kMaxRollbackFrames = 64u;

    RollbackFighterSession();

    // Advances local simulation 1 frame (predicting P2's input as repeat-last until real P2 packet arrives)
    FighterFrameState stepLocalFrame(const PlayerInputCommand& p1LocalInput);

    // Injects authoritative P2 input for a past frame; triggers instant rollback + deterministic resimulation if mispredicted!
    bool receiveRemoteInput(std::uint32_t frame, const PlayerInputCommand& actualP2Input);

    FighterFrameState currentState() const noexcept { return current_; }
    std::uint32_t totalRollbacks() const noexcept { return rollbackEvents_; }
    std::uint32_t totalResimulatedFrames() const noexcept { return resimulatedFrames_; }

    static FighterFrameState simulateDeterministicFrame(const FighterFrameState& prev,
                                                        const PlayerInputCommand& p1,
                                                        const PlayerInputCommand& p2) noexcept;

private:
    struct FrameRecord {
        FighterFrameState stateBefore{};
        PlayerInputCommand p1{};
        PlayerInputCommand p2{};
        bool p2Confirmed{false};
    };
    std::array<FrameRecord, kMaxRollbackFrames> history_{};
    FighterFrameState current_{};
    PlayerInputCommand lastKnownP2_{};
    std::uint32_t rollbackEvents_{0};
    std::uint32_t resimulatedFrames_{0};
};

class SnapshotJitterBuffer {
public:
    explicit SnapshotJitterBuffer(float interpolationDelaySec = 0.050f)
        : delaySec_(interpolationDelaySec) {}

    void pushSnapshot(const AnimeAvatarNetState& snap);
    AnimeAvatarNetState sampleSmooth(float currentClientTimeSec) const noexcept;
    std::size_t bufferedCount() const noexcept { return buffer_.size(); }

private:
    float delaySec_{0.050f};
    std::vector<AnimeAvatarNetState> buffer_;
};

} // namespace sakura
