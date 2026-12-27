// File: src/Networking/NetworkEngine.cpp
#include "NetworkEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace SpaceEngine::Networking {

namespace {

constexpr std::uint32_t kPacketMagic = 0x53454E54u; // "SENT"
constexpr std::uint16_t kProtocolVersion = 1u;
constexpr std::size_t   kHeaderSize = 20u;
constexpr std::size_t   kMaxPayloadBytes = 1360u;
constexpr double        kReliableRetrySec = 0.08;
constexpr int           kMaxReliableRetries = 25;
constexpr double        kPeerTimeoutSec = 5.0;
constexpr float         kPlayerMoveSpeed = 10.0f;

constexpr std::uint16_t kFlagReliable = 1u << 0;
constexpr std::uint16_t kFlagAck      = 1u << 1;

enum MsgType : std::uint8_t {
    MSG_NONE           = 0,
    MSG_CONNECT_REQ    = 1,
    MSG_CONNECT_ACK    = 2,
    MSG_DISCONNECT     = 3,
    MSG_PING           = 4,
    MSG_PONG           = 5,
    MSG_CLIENT_INPUT   = 6,
    MSG_ENTITY_SPAWN   = 7,
    MSG_ENTITY_DESPAWN = 8,
    MSG_TRANSFORM_DELTA= 9,
    MSG_REMOTE_EVENT   = 10,
    MSG_REMOTE_FUNC_REQ= 11,
    MSG_REMOTE_FUNC_RSP= 12
};

#ifdef _WIN32
struct WinsockGuard {
    WinsockGuard() {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    ~WinsockGuard() {
        WSACleanup();
    }
};
static WinsockGuard& EnsureWinsock() {
    static WinsockGuard g;
    return g;
}
constexpr std::uintptr_t kInvalidSock = static_cast<std::uintptr_t>(INVALID_SOCKET);
#else
constexpr std::uintptr_t kInvalidSock = static_cast<std::uintptr_t>(-1);
#endif

class PacketWriter {
public:
    std::vector<std::uint8_t> buf;
    void WriteU8(std::uint8_t v)  { buf.push_back(v); }
    void WriteU16(std::uint16_t v) {
        buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    }
    void WriteU32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) buf.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
    }
    void WriteU64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) buf.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
    }
    void WriteF32(float v) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, 4);
        WriteU32(bits);
    }
    void WriteVec3(const Core::Vec3& v) { WriteF32(v.x); WriteF32(v.y); WriteF32(v.z); }
    void WriteString(const std::string& s, std::size_t maxLen = 512) {
        std::uint16_t n = static_cast<std::uint16_t>(std::min(s.size(), maxLen));
        WriteU16(n);
        buf.insert(buf.end(), s.begin(), s.begin() + n);
    }
};

class PacketReader {
public:
    PacketReader(const std::uint8_t* data, std::size_t len) : m_Data(data), m_Len(len) {}

    bool ReadU8(std::uint8_t& out) {
        if (m_Pos + 1 > m_Len) return false;
        out = m_Data[m_Pos++];
        return true;
    }
    bool ReadU16(std::uint16_t& out) {
        if (m_Pos + 2 > m_Len) return false;
        out = static_cast<std::uint16_t>(m_Data[m_Pos]) | (static_cast<std::uint16_t>(m_Data[m_Pos + 1]) << 8);
        m_Pos += 2;
        return true;
    }
    bool ReadU32(std::uint32_t& out) {
        if (m_Pos + 4 > m_Len) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) out |= (static_cast<std::uint32_t>(m_Data[m_Pos + i]) << (i * 8));
        m_Pos += 4;
        return true;
    }
    bool ReadU64(std::uint64_t& out) {
        if (m_Pos + 8 > m_Len) return false;
        out = 0;
        for (int i = 0; i < 8; ++i) out |= (static_cast<std::uint64_t>(m_Data[m_Pos + i]) << (i * 8));
        m_Pos += 8;
        return true;
    }
    bool ReadF32(float& out) {
        std::uint32_t bits = 0;
        if (!ReadU32(bits)) return false;
        std::memcpy(&out, &bits, 4);
        return std::isfinite(out);
    }
    bool ReadVec3(Core::Vec3& out) {
        return ReadF32(out.x) && ReadF32(out.y) && ReadF32(out.z);
    }
    bool ReadString(std::string& out, std::size_t maxLen = 512) {
        std::uint16_t n = 0;
        if (!ReadU16(n) || n > maxLen || m_Pos + n > m_Len) return false;
        out.assign(reinterpret_cast<const char*>(m_Data + m_Pos), n);
        m_Pos += n;
        return true;
    }
    std::size_t Remaining() const { return m_Len - m_Pos; }

private:
    const std::uint8_t* m_Data = nullptr;
    std::size_t m_Len = 0;
    std::size_t m_Pos = 0;
};

std::vector<std::uint8_t> BuildDatagram(std::uint16_t flags, std::uint32_t seq, std::uint32_t ack,
                                        std::uint8_t msgType, const std::vector<std::uint8_t>& payload) {
    PacketWriter w;
    w.buf.reserve(kHeaderSize + payload.size());
    w.WriteU32(kPacketMagic);
    w.WriteU16(kProtocolVersion);
    w.WriteU16(flags);
    w.WriteU32(seq);
    w.WriteU32(ack);
    w.WriteU8(msgType);
    w.WriteU8(0);
    w.WriteU16(static_cast<std::uint16_t>(payload.size()));
    w.buf.insert(w.buf.end(), payload.begin(), payload.end());
    return w.buf;
}

Core::Vec3 PlayerColorForPeer(std::uint32_t peerId) {
    static const Core::Vec3 kPalette[6] = {
        {0.25f, 0.62f, 0.94f},
        {0.31f, 0.74f, 0.48f},
        {0.92f, 0.56f, 0.24f},
        {0.82f, 0.34f, 0.42f},
        {0.68f, 0.48f, 0.88f},
        {0.88f, 0.78f, 0.30f}
    };
    return kPalette[peerId % 6];
}

} // namespace

NetworkEngine::NetworkEngine() {
#ifdef _WIN32
    EnsureWinsock();
#endif
    m_Socket = kInvalidSock;
    m_StatsWindowStartSec = NowSeconds();
}

NetworkEngine::~NetworkEngine() {
    Stop();
}

double NetworkEngine::NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto kStart = clock::now();
    return std::chrono::duration<double>(clock::now() - kStart).count();
}

void NetworkEngine::BindScene(const std::shared_ptr<Scene::DataModelRoot>& scene) {
    m_Scene = scene;
}

void NetworkEngine::UnbindScene() {
    Stop();
    m_Scene.reset();
}

bool NetworkEngine::OpenUdpSocket(std::uint16_t bindPort, std::string& outError) {
    CloseUdpSocket();

#ifdef _WIN32
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        outError = "UDP socket() failed (WSA error " + std::to_string(WSAGetLastError()) + ")";
        return false;
    }
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    // Avoid WSAECONNRESET on unreachable UDP peers
    BOOL newBehavior = FALSE;
    DWORD bytesReturned = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &newBehavior, sizeof(newBehavior), nullptr, 0, &bytesReturned, nullptr, nullptr);
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        outError = "UDP socket() failed";
        return false;
    }
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(bindPort);

    if (::bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
        outError = "UDP bind(port " + std::to_string(bindPort) + ") failed (WSA error " + std::to_string(WSAGetLastError()) + ")";
        closesocket(s);
#else
        outError = "UDP bind(port " + std::to_string(bindPort) + ") failed";
        close(s);
#endif
        return false;
    }

    sockaddr_in boundAddr{};
#ifdef _WIN32
    int boundLen = sizeof(boundAddr);
#else
    socklen_t boundLen = sizeof(boundAddr);
#endif
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&boundAddr), &boundLen) == 0) {
        m_BoundPort = ntohs(boundAddr.sin_port);
    } else {
        m_BoundPort = bindPort;
    }

    m_Socket = static_cast<std::uintptr_t>(s);
    return true;
}

void NetworkEngine::CloseUdpSocket() {
    if (m_Socket == kInvalidSock) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(m_Socket));
#else
    close(static_cast<int>(m_Socket));
#endif
    m_Socket = kInvalidSock;
    m_BoundPort = 0;
}

bool NetworkEngine::SendRaw(const NetEndpoint& ep, const std::uint8_t* data, std::size_t len) {
    if (m_Socket == kInvalidSock || !data || len == 0 || len > kHeaderSize + kMaxPayloadBytes) return false;
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_addr.s_addr = htonl(ep.ipv4HostOrder);
    dst.sin_port = htons(ep.portHostOrder);
#ifdef _WIN32
    int sent = ::sendto(static_cast<SOCKET>(m_Socket), reinterpret_cast<const char*>(data),
                        static_cast<int>(len), 0, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
    if (sent == static_cast<int>(len)) { ++m_TxCounter; return true; }
    return false;
#else
    ssize_t sent = ::sendto(static_cast<int>(m_Socket), data, len, 0, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
    if (sent == static_cast<ssize_t>(len)) { ++m_TxCounter; return true; }
    return false;
#endif
}

void NetworkEngine::SendAck(const NetEndpoint& ep, std::uint32_t seqToAck) {
    auto pkt = BuildDatagram(kFlagAck, 0, seqToAck, MSG_NONE, {});
    SendRaw(ep, pkt.data(), pkt.size());
}

void NetworkEngine::SendPacketToPeer(PeerState& peer, std::uint8_t msgType, bool reliable, const std::vector<std::uint8_t>& payload) {
    if (payload.size() > kMaxPayloadBytes) return;
    const std::uint32_t seq = peer.nextSendSeq++;
    const std::uint16_t flags = reliable ? kFlagReliable : 0u;
    auto datagram = BuildDatagram(flags, seq, 0, msgType, payload);
    SendRaw(peer.endpoint, datagram.data(), datagram.size());
    if (reliable) {
        PendingReliable pr;
        pr.seq = seq;
        pr.datagram = std::move(datagram);
        pr.lastSendSec = NowSeconds();
        pr.retries = 0;
        peer.pendingReliable.push_back(std::move(pr));
    }
}

SEStatus NetworkEngine::StartServer(std::uint16_t port, std::uint32_t maxClients, std::uint32_t tickRateHz, std::string& outError) {
    Stop();
    if (!OpenUdpSocket(port, outError)) {
        return SE_ERR_IO;
    }
    m_Role = SE_NET_SERVER;
    m_MaxClients = std::clamp(maxClients, 1u, 64u);
    m_TickRateHz = std::clamp(tickRateHz, 10u, 120u);
    m_NextPeerId = 1;
    m_SnapshotAccum = 0.0;
    m_EndpointLabel = "0.0.0.0:" + std::to_string(m_BoundPort);
    m_StatsWindowStartSec = NowSeconds();
    return SE_OK;
}

SEStatus NetworkEngine::ConnectClient(const std::string& ipUtf8, std::uint16_t port, std::string& outError) {
    Stop();
    if (ipUtf8.empty() || port == 0) {
        outError = "Invalid server IP or port";
        return SE_ERR_INVALID_ARG;
    }
    std::string resolvedIp = (ipUtf8 == "localhost") ? "127.0.0.1" : ipUtf8;
    in_addr addr{};
    if (inet_pton(AF_INET, resolvedIp.c_str(), &addr) != 1) {
        outError = "Invalid IPv4 address: " + ipUtf8;
        return SE_ERR_INVALID_ARG;
    }

    if (!OpenUdpSocket(0, outError)) {
        return SE_ERR_IO;
    }

    m_Role = SE_NET_CLIENT;
    m_ClientConnected = false;
    m_LocalPeerId = 0;
    m_LocalAvatarNetId = 0;
    m_PingMs = 0.0f;
    m_ServerPeer = PeerState{};
    m_ServerPeer.endpoint.ipv4HostOrder = ntohl(addr.s_addr);
    m_ServerPeer.endpoint.portHostOrder = port;
    m_ServerPeer.lastHeardSec = NowSeconds();
    m_EndpointLabel = resolvedIp + ":" + std::to_string(port);
    m_StatsWindowStartSec = NowSeconds();

    // Send reliable ConnectReq
    PacketWriter pw;
    pw.WriteU32(kProtocolVersion);
    SendPacketToPeer(m_ServerPeer, MSG_CONNECT_REQ, true, pw.buf);
    return SE_OK;
}

void NetworkEngine::Stop() {
    if (m_Role == SE_NET_CLIENT && m_ClientConnected && m_Socket != kInvalidSock) {
        auto dgram = BuildDatagram(0, m_ServerPeer.nextSendSeq++, 0, MSG_DISCONNECT, {});
        SendRaw(m_ServerPeer.endpoint, dgram.data(), dgram.size());
    } else if (m_Role == SE_NET_SERVER && m_Socket != kInvalidSock) {
        for (auto& kv : m_Peers) {
            auto dgram = BuildDatagram(0, kv.second.nextSendSeq++, 0, MSG_DISCONNECT, {});
            SendRaw(kv.second.endpoint, dgram.data(), dgram.size());
        }
    }

    CloseUdpSocket();
    m_Role = SE_NET_NONE;
    m_ClientConnected = false;
    m_LocalPeerId = 0;
    m_LocalAvatarNetId = 0;
    m_Peers.clear();
    m_EndpointToPeer.clear();
    m_InterpMap.clear();
    m_FuncResponses.clear();
    m_ServerPeer = PeerState{};
    m_EndpointLabel.clear();
    m_PingMs = 0.0f;
    m_TxPerSec = 0;
    m_RxPerSec = 0;
}

std::shared_ptr<Scene::PartInstance> NetworkEngine::FindPartByNetId(std::uint64_t netId) const {
    if (!m_Scene || !m_Scene->workspace() || netId == 0) return nullptr;
    for (const auto& ch : m_Scene->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
        if (part && part->netId() == netId) return part;
    }
    return nullptr;
}

std::vector<std::uint8_t> NetworkEngine::SerializeEntitySpawn(const Scene::PartInstance& part) {
    PacketWriter w;
    w.WriteU64(part.netId());
    w.WriteU32(part.ownerPeerId());
    w.WriteString(part.name(), 64);
    w.WriteString(part.shape(), 24);
    w.WriteVec3(part.position());
    w.WriteVec3(part.rotation());
    w.WriteVec3(part.size());
    w.WriteVec3(part.color());
    w.WriteU8(part.anchored() ? 1 : 0);
    w.WriteF32(part.roughness());
    w.WriteF32(part.metallic());
    return w.buf;
}

void NetworkEngine::ServerSendWorldSnapshot(PeerState& peer) {
    if (!m_Scene || !m_Scene->workspace()) return;
    // Only replicate Workspace entities — ServerStorage is NEVER sent to clients
    for (const auto& ch : m_Scene->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
        if (!part) continue;
        if (!part->replicateTransform() && !part->replicateProperties()) continue;
        SendPacketToPeer(peer, MSG_ENTITY_SPAWN, true, SerializeEntitySpawn(*part));
    }
}

void NetworkEngine::ServerBroadcastEntitySpawn(const Scene::PartInstance& part, std::uint32_t excludePeerId) {
    auto payload = SerializeEntitySpawn(part);
    for (auto& kv : m_Peers) {
        if (kv.first == excludePeerId) continue;
        SendPacketToPeer(kv.second, MSG_ENTITY_SPAWN, true, payload);
    }
}

void NetworkEngine::ServerBroadcastEntityDespawn(std::uint64_t netId) {
    PacketWriter w;
    w.WriteU64(netId);
    for (auto& kv : m_Peers) {
        SendPacketToPeer(kv.second, MSG_ENTITY_DESPAWN, true, w.buf);
    }
}

void NetworkEngine::ServerBroadcastTransformDeltas() {
    if (!m_Scene || !m_Scene->workspace() || m_Peers.empty()) return;

    // Pack multiple entities per UDP packet (each entry = 8 + 48 = 56 bytes, up to 20 per datagram = 1120 bytes)
    std::vector<std::shared_ptr<Scene::PartInstance>> repParts;
    for (const auto& ch : m_Scene->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
        if (part && part->replicateTransform() && part->name() != "Baseplate") {
            repParts.push_back(part);
        }
    }
    if (repParts.empty()) return;

    std::size_t idx = 0;
    while (idx < repParts.size()) {
        std::size_t batch = std::min<std::size_t>(20, repParts.size() - idx);
        PacketWriter w;
        w.WriteU16(static_cast<std::uint16_t>(batch));
        for (std::size_t i = 0; i < batch; ++i) {
            const auto& p = *repParts[idx + i];
            w.WriteU64(p.netId());
            w.WriteVec3(p.position());
            w.WriteVec3(p.rotation());
            w.WriteVec3(p.size());
            w.WriteVec3(p.color());
        }
        for (auto& kv : m_Peers) {
            SendPacketToPeer(kv.second, MSG_TRANSFORM_DELTA, false, w.buf);
        }
        idx += batch;
    }
}

void NetworkEngine::ServerDisconnectPeer(std::uint32_t peerId) {
    auto it = m_Peers.find(peerId);
    if (it == m_Peers.end()) return;

    const std::uint64_t avatarNetId = it->second.avatarNetId;
    const NetEndpoint ep = it->second.endpoint;
    m_EndpointToPeer.erase(ep);
    m_Peers.erase(it);

    if (m_Scene && avatarNetId != 0) {
        auto av = FindPartByNetId(avatarNetId);
        if (av) {
            m_Scene->removeChildByUuid(av->uuid());
        }
        ServerBroadcastEntityDespawn(avatarNetId);
    }
}

void NetworkEngine::ProcessDatagram(const NetEndpoint& from, const std::uint8_t* data, std::size_t len) {
    if (len < kHeaderSize || len > kHeaderSize + kMaxPayloadBytes) return;
    ++m_RxCounter;

    PacketReader hdr(data, kHeaderSize);
    std::uint32_t magic = 0, seq = 0, ack = 0;
    std::uint16_t version = 0, flags = 0, payloadLen = 0;
    std::uint8_t msgType = 0, reserved = 0;
    if (!hdr.ReadU32(magic) || !hdr.ReadU16(version) || !hdr.ReadU16(flags) ||
        !hdr.ReadU32(seq) || !hdr.ReadU32(ack) || !hdr.ReadU8(msgType) ||
        !hdr.ReadU8(reserved) || !hdr.ReadU16(payloadLen)) {
        return;
    }
    if (magic != kPacketMagic || version != kProtocolVersion) return;
    if (payloadLen != len - kHeaderSize || payloadLen > kMaxPayloadBytes) return;

    const std::uint8_t* payload = data + kHeaderSize;

    // Handle ACK packets
    if (flags & kFlagAck) {
        if (m_Role == SE_NET_CLIENT && from == m_ServerPeer.endpoint) {
            auto& pend = m_ServerPeer.pendingReliable;
            pend.erase(std::remove_if(pend.begin(), pend.end(), [ack](const PendingReliable& pr) { return pr.seq == ack; }), pend.end());
            m_ServerPeer.lastHeardSec = NowSeconds();
        } else if (m_Role == SE_NET_SERVER) {
            auto itEp = m_EndpointToPeer.find(from);
            if (itEp != m_EndpointToPeer.end()) {
                auto itP = m_Peers.find(itEp->second);
                if (itP != m_Peers.end()) {
                    auto& pend = itP->second.pendingReliable;
                    pend.erase(std::remove_if(pend.begin(), pend.end(), [ack](const PendingReliable& pr) { return pr.seq == ack; }), pend.end());
                    itP->second.lastHeardSec = NowSeconds();
                }
            }
        }
        return;
    }

    // Send ACK immediately for reliable packets & deduplicate
    if (flags & kFlagReliable) {
        SendAck(from, seq);
        PeerState* targetPeer = nullptr;
        if (m_Role == SE_NET_CLIENT && from == m_ServerPeer.endpoint) {
            targetPeer = &m_ServerPeer;
        } else if (m_Role == SE_NET_SERVER) {
            auto itEp = m_EndpointToPeer.find(from);
            if (itEp != m_EndpointToPeer.end()) {
                auto itP = m_Peers.find(itEp->second);
                if (itP != m_Peers.end()) targetPeer = &itP->second;
            }
        }
        if (targetPeer) {
            if (!targetPeer->seenReliableSet.insert(seq).second) {
                return; // Duplicate reliable packet already processed
            }
            targetPeer->seenReliableOrder.push_back(seq);
            if (targetPeer->seenReliableOrder.size() > 512) {
                targetPeer->seenReliableSet.erase(targetPeer->seenReliableOrder.front());
                targetPeer->seenReliableOrder.pop_front();
            }
        }
    }

    if (m_Role == SE_NET_SERVER) {
        HandleServerPacket(from, msgType, seq, payload, payloadLen);
    } else if (m_Role == SE_NET_CLIENT) {
        HandleClientPacket(from, msgType, seq, payload, payloadLen);
    }
}

void NetworkEngine::HandleServerPacket(const NetEndpoint& from, std::uint8_t msgType, std::uint32_t seq, const std::uint8_t* payload, std::size_t len) {
    const double now = NowSeconds();
    PacketReader r(payload, len);

    if (msgType == MSG_CONNECT_REQ) {
        auto itExisting = m_EndpointToPeer.find(from);
        if (itExisting != m_EndpointToPeer.end()) {
            // Re-send ConnectAck if client retried
            auto itP = m_Peers.find(itExisting->second);
            if (itP != m_Peers.end()) {
                PacketWriter ackW;
                ackW.WriteU32(itP->second.peerId);
                ackW.WriteU64(itP->second.avatarNetId);
                SendPacketToPeer(itP->second, MSG_CONNECT_ACK, true, ackW.buf);
            }
            return;
        }
        if (m_Peers.size() >= m_MaxClients) return;

        const std::uint32_t peerId = m_NextPeerId++;
        PeerState peer;
        peer.peerId = peerId;
        peer.endpoint = from;
        peer.lastHeardSec = now;

        // Authoritatively spawn Player avatar in Workspace
        if (m_Scene && m_Scene->workspace()) {
            std::uint64_t uuid = m_Scene->allocateUuid();
            auto avatar = std::make_shared<Scene::PartInstance>("Player_" + std::to_string(peerId), uuid);
            avatar->setShape("Cylinder");
            avatar->setSize({1.2f, 2.4f, 1.2f});
            float spawnX = static_cast<float>((static_cast<int>(peerId) - 1) * 3) - 1.5f;
            avatar->setPosition({spawnX, 1.2f, 0.0f});
            avatar->setColor(PlayerColorForPeer(peerId));
            avatar->setAnchored(true);
            avatar->setRoughness(0.32f);
            avatar->setNetId(uuid);
            avatar->setOwnerPeerId(peerId);
            avatar->setReplicateTransform(true);
            avatar->setReplicateProperties(true);
            avatar->setParent(m_Scene->workspace());
            peer.avatarNetId = uuid;

            // Inform all existing clients about the new player
            ServerBroadcastEntitySpawn(*avatar, peerId);
        }

        m_EndpointToPeer[from] = peerId;
        auto [itIns, ok] = m_Peers.emplace(peerId, std::move(peer));
        (void)ok;

        PacketWriter ackW;
        ackW.WriteU32(itIns->second.peerId);
        ackW.WriteU64(itIns->second.avatarNetId);
        SendPacketToPeer(itIns->second, MSG_CONNECT_ACK, true, ackW.buf);

        // Late-join full world sync for the new client
        ServerSendWorldSnapshot(itIns->second);
        return;
    }

    auto itEp = m_EndpointToPeer.find(from);
    if (itEp == m_EndpointToPeer.end()) return;
    auto itPeer = m_Peers.find(itEp->second);
    if (itPeer == m_Peers.end()) return;
    PeerState& peer = itPeer->second;
    peer.lastHeardSec = now;

    if (msgType == MSG_DISCONNECT) {
        ServerDisconnectPeer(peer.peerId);
        return;
    }

    if (msgType == MSG_PING) {
        std::uint64_t clientStamp = 0;
        if (r.ReadU64(clientStamp)) {
            PacketWriter pw;
            pw.WriteU64(clientStamp);
            SendPacketToPeer(peer, MSG_PONG, false, pw.buf);
        }
        return;
    }

    if (msgType == MSG_CLIENT_INPUT) {
        if (seq <= peer.lastInputSeq) return; // Drop stale input
        float mx = 0.0f, my = 0.0f, mz = 0.0f, yaw = 0.0f;
        std::uint32_t btns = 0;
        if (r.ReadF32(mx) && r.ReadF32(my) && r.ReadF32(mz) && r.ReadF32(yaw) && r.ReadU32(btns)) {
            peer.lastInputSeq = seq;
            // Authoritative input clamping (anti-cheat)
            peer.moveX = std::clamp(mx, -1.0f, 1.0f);
            peer.moveY = std::clamp(my, -1.0f, 1.0f);
            peer.moveZ = std::clamp(mz, -1.0f, 1.0f);
            peer.yawDeg = std::fmod(yaw, 360.0f);
            peer.buttons = btns;
        }
        return;
    }

    if (msgType == MSG_REMOTE_EVENT) {
        std::string evName, evPayload;
        if (r.ReadString(evName, 128) && r.ReadString(evPayload, 1024)) {
            if (m_ServerEventHandler) {
                m_ServerEventHandler(peer.peerId, evName, evPayload);
            }
        }
        return;
    }

    if (msgType == MSG_REMOTE_FUNC_REQ) {
        std::uint32_t callId = 0;
        std::string fnName, fnPayload;
        if (r.ReadU32(callId) && r.ReadString(fnName, 128) && r.ReadString(fnPayload, 900)) {
            std::string resp;
            if (m_ServerFuncHandler) {
                resp = m_ServerFuncHandler(peer.peerId, fnName, fnPayload);
            } else {
                resp = "OK";
            }
            PacketWriter rw;
            rw.WriteU32(callId);
            rw.WriteString(resp, 1024);
            SendPacketToPeer(peer, MSG_REMOTE_FUNC_RSP, true, rw.buf);
        }
        return;
    }
}

void NetworkEngine::HandleClientPacket(const NetEndpoint& from, std::uint8_t msgType, std::uint32_t seq, const std::uint8_t* payload, std::size_t len) {
    if (!(from == m_ServerPeer.endpoint)) return;
    const double now = NowSeconds();
    m_ServerPeer.lastHeardSec = now;
    PacketReader r(payload, len);

    if (msgType == MSG_CONNECT_ACK) {
        std::uint32_t pid = 0;
        std::uint64_t avId = 0;
        if (r.ReadU32(pid) && r.ReadU64(avId)) {
            m_LocalPeerId = pid;
            m_LocalAvatarNetId = avId;
            m_ClientConnected = true;
        }
        return;
    }

    if (msgType == MSG_DISCONNECT) {
        m_ClientConnected = false;
        return;
    }

    if (msgType == MSG_PONG) {
        std::uint64_t stampUs = 0;
        if (r.ReadU64(stampUs)) {
            std::uint64_t nowUs = static_cast<std::uint64_t>(now * 1e6);
            if (nowUs >= stampUs) {
                float sampleMs = static_cast<float>(nowUs - stampUs) * 0.001f;
                m_PingMs = (m_PingMs <= 0.001f) ? sampleMs : (m_PingMs * 0.7f + sampleMs * 0.3f);
            }
        }
        return;
    }

    if (msgType == MSG_ENTITY_SPAWN) {
        if (!m_Scene || !m_Scene->workspace()) return;
        std::uint64_t netId = 0;
        std::uint32_t ownerPeer = 0;
        std::string name, shape;
        Core::Vec3 pos{}, rot{}, sz{}, col{};
        std::uint8_t anchored = 0;
        float rough = 0.35f, metal = 0.0f;
        if (!r.ReadU64(netId) || !r.ReadU32(ownerPeer) || !r.ReadString(name, 64) ||
            !r.ReadString(shape, 24) || !r.ReadVec3(pos) || !r.ReadVec3(rot) ||
            !r.ReadVec3(sz) || !r.ReadVec3(col) || !r.ReadU8(anchored) ||
            !r.ReadF32(rough) || !r.ReadF32(metal)) {
            return;
        }
        if (shape != "Cube" && shape != "Sphere" && shape != "Cylinder" && shape != "Wedge") shape = "Cube";

        auto part = FindPartByNetId(netId);
        if (!part) {
            m_Scene->registerExistingUuid(netId);
            part = std::make_shared<Scene::PartInstance>(name, netId);
            part->setNetId(netId);
            part->setParent(m_Scene->workspace());
        }
        part->setName(name);
        part->setShape(shape);
        part->setPosition(pos);
        part->setRotation(rot);
        part->setSize(sz);
        part->setColor(col);
        part->setAnchored(anchored != 0);
        part->setRoughness(rough);
        part->setMetallic(metal);
        part->setOwnerPeerId(ownerPeer);

        InterpTarget& it = m_InterpMap[netId];
        it.targetPos = pos;
        it.targetRot = rot;
        it.targetSize = sz;
        it.targetColor = col;
        it.initialized = true;
        return;
    }

    if (msgType == MSG_ENTITY_DESPAWN) {
        std::uint64_t netId = 0;
        if (r.ReadU64(netId) && m_Scene) {
            auto part = FindPartByNetId(netId);
            if (part && part->name() != "Baseplate") {
                m_Scene->removeChildByUuid(part->uuid());
            }
            m_InterpMap.erase(netId);
        }
        return;
    }

    if (msgType == MSG_TRANSFORM_DELTA) {
        std::uint16_t count = 0;
        if (!r.ReadU16(count) || count > 32) return;
        for (std::uint16_t i = 0; i < count; ++i) {
            std::uint64_t netId = 0;
            Core::Vec3 pos{}, rot{}, sz{}, col{};
            if (!r.ReadU64(netId) || !r.ReadVec3(pos) || !r.ReadVec3(rot) || !r.ReadVec3(sz) || !r.ReadVec3(col)) {
                return;
            }
            InterpTarget& it = m_InterpMap[netId];
            if (it.initialized && seq <= it.lastSeq) continue; // Ignore stale out-of-order snapshot
            it.lastSeq = seq;
            it.targetPos = pos;
            it.targetRot = rot;
            it.targetSize = sz;
            it.targetColor = col;
            it.initialized = true;
        }
        return;
    }

    if (msgType == MSG_REMOTE_EVENT) {
        std::string evName, evPayload;
        if (r.ReadString(evName, 128) && r.ReadString(evPayload, 1024)) {
            if (m_ClientEventHandler) {
                m_ClientEventHandler(evName, evPayload);
            }
        }
        return;
    }

    if (msgType == MSG_REMOTE_FUNC_RSP) {
        std::uint32_t callId = 0;
        std::string resp;
        if (r.ReadU32(callId) && r.ReadString(resp, 1024)) {
            m_FuncResponses[callId] = std::move(resp);
        }
        return;
    }
}

void NetworkEngine::ClientApplyInterpolation(float dtSeconds) {
    if (!m_Scene) return;
    const float alpha = std::clamp(dtSeconds * 22.0f, 0.0f, 1.0f);
    for (const auto& kv : m_InterpMap) {
        if (!kv.second.initialized) continue;
        auto part = FindPartByNetId(kv.first);
        if (!part) continue;

        Core::Vec3 curPos = part->position();
        Core::Vec3 diff = kv.second.targetPos - curPos;
        if (diff.lengthSq() > 400.0f) {
            part->setPosition(kv.second.targetPos); // Snap on large teleport
        } else {
            part->setPosition(curPos + diff * alpha);
        }
        Core::Vec3 curRot = part->rotation();
        part->setRotation(curRot + (kv.second.targetRot - curRot) * alpha);
        part->setSize(kv.second.targetSize);
        part->setColor(kv.second.targetColor);
    }
}

void NetworkEngine::Poll(float dtSeconds) {
    if (m_Role == SE_NET_NONE || m_Socket == kInvalidSock) return;

    const double now = NowSeconds();
    const float dt = std::clamp(dtSeconds, 0.0f, 0.1f);

    // 1. Drain all incoming UDP datagrams (bounded per tick to avoid DoS spin)
    std::uint8_t rxBuf[kHeaderSize + kMaxPayloadBytes + 64];
    for (int i = 0; i < 256; ++i) {
        sockaddr_in src{};
#ifdef _WIN32
        int srcLen = sizeof(src);
        int n = ::recvfrom(static_cast<SOCKET>(m_Socket), reinterpret_cast<char*>(rxBuf),
                           static_cast<int>(sizeof(rxBuf)), 0, reinterpret_cast<sockaddr*>(&src), &srcLen);
#else
        socklen_t srcLen = sizeof(src);
        ssize_t n = ::recvfrom(static_cast<int>(m_Socket), rxBuf, sizeof(rxBuf), 0,
                               reinterpret_cast<sockaddr*>(&src), &srcLen);
#endif
        if (n <= 0) break;
        NetEndpoint ep{ ntohl(src.sin_addr.s_addr), ntohs(src.sin_port) };
        ProcessDatagram(ep, rxBuf, static_cast<std::size_t>(n));
    }

    // 2. Role-specific simulation & reliable retransmissions
    auto pumpReliable = [&](PeerState& peer) -> bool {
        for (auto& pr : peer.pendingReliable) {
            if (now - pr.lastSendSec >= kReliableRetrySec) {
                if (pr.retries >= kMaxReliableRetries) return false;
                SendRaw(peer.endpoint, pr.datagram.data(), pr.datagram.size());
                pr.lastSendSec = now;
                ++pr.retries;
            }
        }
        return true;
    };

    if (m_Role == SE_NET_SERVER) {
        std::vector<std::uint32_t> timedOut;
        for (auto& kv : m_Peers) {
            PeerState& peer = kv.second;
            if (!pumpReliable(peer) || (now - peer.lastHeardSec > kPeerTimeoutSec)) {
                timedOut.push_back(kv.first);
                continue;
            }
            // Authoritatively apply validated player input to player's avatar
            if (peer.avatarNetId != 0) {
                auto av = FindPartByNetId(peer.avatarNetId);
                if (av) {
                    Core::Vec3 p = av->position();
                    p.x += peer.moveX * kPlayerMoveSpeed * dt;
                    p.y = std::max(1.2f, p.y + peer.moveY * kPlayerMoveSpeed * dt);
                    p.z += peer.moveZ * kPlayerMoveSpeed * dt;
                    av->setPosition(p);
                    Core::Vec3 r = av->rotation();
                    r.y = peer.yawDeg;
                    av->setRotation(r);
                }
            }
        }
        for (std::uint32_t pid : timedOut) {
            ServerDisconnectPeer(pid);
        }

        // Broadcast authoritative transform snapshots at configured tickrate
        m_SnapshotAccum += dt;
        const double interval = 1.0 / static_cast<double>(std::max(m_TickRateHz, 10u));
        if (m_SnapshotAccum >= interval) {
            m_SnapshotAccum = 0.0;
            ServerBroadcastTransformDeltas();
        }
    } else if (m_Role == SE_NET_CLIENT) {
        if (!pumpReliable(m_ServerPeer) || (m_ClientConnected && (now - m_ServerPeer.lastHeardSec > kPeerTimeoutSec))) {
            m_ClientConnected = false;
        }
        if (m_ClientConnected && (now - m_LastPingSentSec >= 0.5)) {
            m_LastPingSentSec = now;
            PacketWriter pw;
            pw.WriteU64(static_cast<std::uint64_t>(now * 1e6));
            SendPacketToPeer(m_ServerPeer, MSG_PING, false, pw.buf);
        }
        ClientApplyInterpolation(dt);
    }

    // 3. Telemetry window update (1s)
    if (now - m_StatsWindowStartSec >= 1.0) {
        m_TxPerSec = m_TxCounter;
        m_RxPerSec = m_RxCounter;
        m_TxCounter = 0;
        m_RxCounter = 0;
        m_StatsWindowStartSec = now;
    }
}

SEStatus NetworkEngine::SendClientInput(float moveX, float moveY, float moveZ, float yawDeg, std::uint32_t buttons) {
    if (m_Role != SE_NET_CLIENT || !m_ClientConnected) return SE_ERR_STATE;
    PacketWriter w;
    w.WriteF32(std::clamp(moveX, -1.0f, 1.0f));
    w.WriteF32(std::clamp(moveY, -1.0f, 1.0f));
    w.WriteF32(std::clamp(moveZ, -1.0f, 1.0f));
    w.WriteF32(std::isfinite(yawDeg) ? yawDeg : 0.0f);
    w.WriteU32(buttons);
    SendPacketToPeer(m_ServerPeer, MSG_CLIENT_INPUT, false, w.buf);
    return SE_OK;
}

bool NetworkEngine::FireServer(const std::string& eventName, const std::string& payload) {
    if (m_Role != SE_NET_CLIENT || !m_ClientConnected || eventName.empty()) return false;
    PacketWriter w;
    w.WriteString(eventName, 128);
    w.WriteString(payload, 1024);
    SendPacketToPeer(m_ServerPeer, MSG_REMOTE_EVENT, true, w.buf);
    return true;
}

bool NetworkEngine::FireClient(std::uint32_t peerId, const std::string& eventName, const std::string& payload) {
    if (m_Role != SE_NET_SERVER || eventName.empty()) return false;
    auto it = m_Peers.find(peerId);
    if (it == m_Peers.end()) return false;
    PacketWriter w;
    w.WriteString(eventName, 128);
    w.WriteString(payload, 1024);
    SendPacketToPeer(it->second, MSG_REMOTE_EVENT, true, w.buf);
    return true;
}

bool NetworkEngine::FireAllClients(const std::string& eventName, const std::string& payload) {
    if (m_Role != SE_NET_SERVER || eventName.empty()) return false;
    PacketWriter w;
    w.WriteString(eventName, 128);
    w.WriteString(payload, 1024);
    for (auto& kv : m_Peers) {
        SendPacketToPeer(kv.second, MSG_REMOTE_EVENT, true, w.buf);
    }
    return true;
}

bool NetworkEngine::InvokeServer(const std::string& funcName, const std::string& payload, std::string& outResponse, int timeoutMs) {
    if (m_Role != SE_NET_CLIENT || !m_ClientConnected || funcName.empty()) return false;
    const std::uint32_t callId = m_NextFuncCallId++;
    PacketWriter w;
    w.WriteU32(callId);
    w.WriteString(funcName, 128);
    w.WriteString(payload, 900);
    SendPacketToPeer(m_ServerPeer, MSG_REMOTE_FUNC_REQ, true, w.buf);

    const double deadline = NowSeconds() + static_cast<double>(std::clamp(timeoutMs, 50, 5000)) * 0.001;
    while (NowSeconds() < deadline) {
        Poll(0.005f);
        auto it = m_FuncResponses.find(callId);
        if (it != m_FuncResponses.end()) {
            outResponse = std::move(it->second);
            m_FuncResponses.erase(it);
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

void NetworkEngine::FillStats(SENetStats& outStats) const {
    std::memset(&outStats, 0, sizeof(outStats));
    outStats.role = m_Role;
    outStats.connected = IsConnected() ? 1 : 0;
    outStats.localPeerId = m_LocalPeerId;
    outStats.localAvatarNetId = m_LocalAvatarNetId;
    outStats.pingMs = m_PingMs;
    outStats.packetsSentPerSec = m_TxPerSec;
    outStats.packetsRecvPerSec = m_RxPerSec;
    outStats.port = m_BoundPort;
    std::snprintf(outStats.endpointLabel, sizeof(outStats.endpointLabel), "%s", m_EndpointLabel.c_str());

    if (m_Role == SE_NET_SERVER) {
        outStats.playerCount = static_cast<std::uint32_t>(m_Peers.size());
    } else if (m_Role == SE_NET_CLIENT && m_ClientConnected && m_Scene && m_Scene->workspace()) {
        std::uint32_t players = 0;
        for (const auto& ch : m_Scene->workspace()->children()) {
            auto p = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
            if (p && p->ownerPeerId() != 0) ++players;
        }
        outStats.playerCount = players;
    }

    if (m_Scene && m_Scene->workspace()) {
        std::uint32_t repCount = 0;
        for (const auto& ch : m_Scene->workspace()->children()) {
            auto p = std::dynamic_pointer_cast<Scene::PartInstance>(ch);
            if (p && (p->replicateTransform() || p->replicateProperties())) ++repCount;
        }
        outStats.replicatedEntityCount = repCount;
    }
}

} // namespace SpaceEngine::Networking
