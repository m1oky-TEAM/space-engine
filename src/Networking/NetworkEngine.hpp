// File: src/Networking/NetworkEngine.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include "../../Engine/Scene/DataModel/DataModel.hpp"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SpaceEngine::Networking {

struct NetEndpoint {
    std::uint32_t ipv4HostOrder = 0; // e.g. 0x7F000001 for 127.0.0.1
    std::uint16_t portHostOrder = 0;

    bool operator==(const NetEndpoint& o) const {
        return ipv4HostOrder == o.ipv4HostOrder && portHostOrder == o.portHostOrder;
    }
};

struct NetEndpointHash {
    std::size_t operator()(const NetEndpoint& e) const noexcept {
        return (static_cast<std::size_t>(e.ipv4HostOrder) << 16) ^ static_cast<std::size_t>(e.portHostOrder);
    }
};

class NetworkEngine {
public:
    using ServerEventHandler = std::function<void(std::uint32_t senderPeerId, const std::string& eventName, const std::string& payload)>;
    using ClientEventHandler = std::function<void(const std::string& eventName, const std::string& payload)>;
    using ServerFuncHandler  = std::function<std::string(std::uint32_t senderPeerId, const std::string& funcName, const std::string& payload)>;

    NetworkEngine();
    ~NetworkEngine();

    NetworkEngine(const NetworkEngine&) = delete;
    NetworkEngine& operator=(const NetworkEngine&) = delete;

    void BindScene(const std::shared_ptr<Scene::DataModelRoot>& scene);
    void UnbindScene();

    SEStatus StartServer(std::uint16_t port, std::uint32_t maxClients, std::uint32_t tickRateHz, std::string& outError);
    SEStatus ConnectClient(const std::string& ipUtf8, std::uint16_t port, std::string& outError);
    void Stop();

    void Poll(float dtSeconds);
    SEStatus SendClientInput(float moveX, float moveY, float moveZ, float yawDeg, std::uint32_t buttons);

    // RemoteEvent & RemoteFunction API
    bool FireServer(const std::string& eventName, const std::string& payload);
    bool FireClient(std::uint32_t peerId, const std::string& eventName, const std::string& payload);
    bool FireAllClients(const std::string& eventName, const std::string& payload);
    bool InvokeServer(const std::string& funcName, const std::string& payload, std::string& outResponse, int timeoutMs = 1500);

    void SetServerEventHandler(ServerEventHandler cb) { m_ServerEventHandler = std::move(cb); }
    void SetClientEventHandler(ClientEventHandler cb) { m_ClientEventHandler = std::move(cb); }
    void SetServerFuncHandler(ServerFuncHandler cb)   { m_ServerFuncHandler  = std::move(cb); }

    SENetRole GetRole() const { return m_Role; }
    std::uint32_t GetLocalPeerId() const { return m_LocalPeerId; }
    bool IsConnected() const { return m_Role == SE_NET_SERVER || (m_Role == SE_NET_CLIENT && m_ClientConnected); }
    void FillStats(SENetStats& outStats) const;

private:
    struct PendingReliable {
        std::uint32_t seq = 0;
        std::vector<std::uint8_t> datagram;
        double lastSendSec = 0.0;
        int retries = 0;
    };

    struct PeerState {
        std::uint32_t peerId = 0;
        NetEndpoint endpoint{};
        std::uint64_t avatarNetId = 0;
        double lastHeardSec = 0.0;
        std::uint32_t nextSendSeq = 1;
        std::uint32_t lastInputSeq = 0;
        std::deque<std::uint32_t> seenReliableOrder;
        std::unordered_set<std::uint32_t> seenReliableSet;
        std::vector<PendingReliable> pendingReliable;

        // Latest authoritative validated input
        float moveX = 0.0f;
        float moveY = 0.0f;
        float moveZ = 0.0f;
        float yawDeg = 0.0f;
        std::uint32_t buttons = 0;
    };

    struct InterpTarget {
        Core::Vec3 targetPos{};
        Core::Vec3 targetRot{};
        Core::Vec3 targetSize{1.0f, 1.0f, 1.0f};
        Core::Vec3 targetColor{0.6f, 0.6f, 0.6f};
        std::uint32_t lastSeq = 0;
        bool initialized = false;
    };

    static double NowSeconds();
    bool OpenUdpSocket(std::uint16_t bindPort, std::string& outError);
    void CloseUdpSocket();
    bool SendRaw(const NetEndpoint& ep, const std::uint8_t* data, std::size_t len);
    void SendAck(const NetEndpoint& ep, std::uint32_t seqToAck);
    void SendPacketToPeer(PeerState& peer, std::uint8_t msgType, bool reliable, const std::vector<std::uint8_t>& payload);

    void ProcessDatagram(const NetEndpoint& from, const std::uint8_t* data, std::size_t len);
    void HandleServerPacket(const NetEndpoint& from, std::uint8_t msgType, std::uint32_t seq, const std::uint8_t* payload, std::size_t len);
    void HandleClientPacket(const NetEndpoint& from, std::uint8_t msgType, std::uint32_t seq, const std::uint8_t* payload, std::size_t len);

    void ServerSendWorldSnapshot(PeerState& peer);
    void ServerBroadcastEntitySpawn(const Scene::PartInstance& part, std::uint32_t excludePeerId = 0);
    void ServerBroadcastEntityDespawn(std::uint64_t netId);
    void ServerBroadcastTransformDeltas();
    void ServerDisconnectPeer(std::uint32_t peerId);

    void ClientApplyInterpolation(float dtSeconds);
    std::shared_ptr<Scene::PartInstance> FindPartByNetId(std::uint64_t netId) const;

    static std::vector<std::uint8_t> SerializeEntitySpawn(const Scene::PartInstance& part);

    std::shared_ptr<Scene::DataModelRoot> m_Scene;
    SENetRole m_Role = SE_NET_NONE;
    std::uintptr_t m_Socket = static_cast<std::uintptr_t>(~0ULL);
    std::uint16_t m_BoundPort = 0;
    std::uint32_t m_MaxClients = 16;
    std::uint32_t m_TickRateHz = 30;
    std::string m_EndpointLabel;

    // Server state
    std::uint32_t m_NextPeerId = 1;
    std::unordered_map<std::uint32_t, PeerState> m_Peers;
    std::unordered_map<NetEndpoint, std::uint32_t, NetEndpointHash> m_EndpointToPeer;
    double m_SnapshotAccum = 0.0;

    // Client state
    PeerState m_ServerPeer{};
    bool m_ClientConnected = false;
    std::uint32_t m_LocalPeerId = 0;
    std::uint64_t m_LocalAvatarNetId = 0;
    double m_LastPingSentSec = 0.0;
    float m_PingMs = 0.0f;
    std::unordered_map<std::uint64_t, InterpTarget> m_InterpMap;
    std::uint32_t m_NextFuncCallId = 1;
    std::unordered_map<std::uint32_t, std::string> m_FuncResponses;

    // Telemetry
    double m_StatsWindowStartSec = 0.0;
    std::uint32_t m_TxCounter = 0;
    std::uint32_t m_RxCounter = 0;
    std::uint32_t m_TxPerSec = 0;
    std::uint32_t m_RxPerSec = 0;

    ServerEventHandler m_ServerEventHandler;
    ClientEventHandler m_ClientEventHandler;
    ServerFuncHandler  m_ServerFuncHandler;
};

} // namespace SpaceEngine::Networking
