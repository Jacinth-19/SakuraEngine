#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/engine/ECSAnimation.hpp"

namespace sakura {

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

    bool isValid() const noexcept { return fd_ >= 0; }
    std::uint16_t boundPort() const noexcept { return boundPort_; }

private:
    int fd_ = -1;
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

} // namespace sakura
