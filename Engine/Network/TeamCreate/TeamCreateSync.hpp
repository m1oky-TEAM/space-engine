// File: Engine/Network/TeamCreate/TeamCreateSync.hpp
#pragma once

#include "../../Scene/DataModel/DataModel.hpp"
#include <unordered_map>
#include <vector>
#include <string>
#include <cstdint>

namespace SpaceEngine::Network {

using namespace SpaceEngine::Core;
using namespace SpaceEngine::Scene;

struct LamportTimestamp {
    std::uint64_t counter = 0;
    std::uint32_t peerId = 0;

    bool operator>(const LamportTimestamp& other) const {
        if (counter != other.counter) return counter > other.counter;
        return peerId > other.peerId;
    }
};

struct CRDTPropertyOp {
    std::uint64_t targetUuid = 0;
    std::string propertyName;
    PropertyValue newValue;
    LamportTimestamp timestamp;
};

struct RemotePeerPresence {
    std::uint32_t peerId = 0;
    std::string githubUsername;
    Vec3 cameraPosition;
    Vec3 cameraLookDir;
    Vec3 worldCursorHit;
    std::uint64_t selectedInstanceUuid = 0;
    Vec3 highlightColor{0.15f, 0.65f, 1.0f};
};

class TeamCreateSession {
public:
    explicit TeamCreateSession(std::uint32_t localPeerId) : m_localPeerId(localPeerId) {}

    // 1. Локальное изменение свойства с генерацией CRDT-операции
    CRDTPropertyOp commitLocalPropertyChange(const std::shared_ptr<Instance>& inst,
                                             const std::string& propName,
                                             const PropertyValue& val) {
        m_lamportClock++;
        LamportTimestamp ts{m_lamportClock, m_localPeerId};

        std::string key = std::to_string(inst->uuid()) + ":" + propName;
        m_lwwState[key] = ts;
        inst->setProperty(propName, val);

        CRDTPropertyOp op{inst->uuid(), propName, val, ts};
        m_pendingDeltaQueue.push_back(op);
        return op;
    }

    // 2. Применение входящей CRDT-операции от другого участника Team Create
    bool applyRemoteCRDTOp(const std::shared_ptr<DataModelRoot>& root, const CRDTPropertyOp& op) {
        m_lamportClock = std::max(m_lamportClock, op.timestamp.counter) + 1;
        std::string key = std::to_string(op.targetUuid) + ":" + op.propertyName;

        auto it = m_lwwState.find(key);
        if (it != m_lwwState.end() && !(op.timestamp > it->second)) {
            // Устаревший пакет отбрасывается по правилу Last-Write-Wins
            return false;
        }

        m_lwwState[key] = op.timestamp;
        if (auto target = findInstanceByUuid(root, op.targetUuid)) {
            return target->setProperty(op.propertyName, op.newValue);
        }
        return false;
    }

    // 3. Дельта-сериализация очереди изменений в компактный бинарный буфер UDP/WebSocket
    std::vector<std::uint8_t> flushCompressedDeltaPacket() {
        std::vector<std::uint8_t> packet;
        // Схлопываем повторные правки одного и того же свойства за кадр (Delta Compression)
        std::unordered_map<std::string, CRDTPropertyOp> compacted;
        for (const auto& op : m_pendingDeltaQueue) {
            compacted[std::to_string(op.targetUuid) + ":" + op.propertyName] = op;
        }
        m_pendingDeltaQueue.clear();

        std::uint32_t count = static_cast<std::uint32_t>(compacted.size());
        appendRaw(packet, count);
        for (const auto& [k, op] : compacted) {
            appendRaw(packet, op.targetUuid);
            appendRaw(packet, op.timestamp.counter);
            appendRaw(packet, op.timestamp.peerId);
            appendString(packet, op.propertyName);
        }
        return packet;
    }

    void updateRemotePeerPresence(const RemotePeerPresence& presence) {
        m_peers[presence.peerId] = presence;
    }

    const std::unordered_map<std::uint32_t, RemotePeerPresence>& activePeers() const {
        return m_peers;
    }

private:
    std::uint32_t m_localPeerId = 1;
    std::uint64_t m_lamportClock = 0;
    std::unordered_map<std::string, LamportTimestamp> m_lwwState;
    std::vector<CRDTPropertyOp> m_pendingDeltaQueue;
    std::unordered_map<std::uint32_t, RemotePeerPresence> m_peers;

    std::shared_ptr<Instance> findInstanceByUuid(const std::shared_ptr<Instance>& node, std::uint64_t uuid) const {
        if (!node) return nullptr;
        if (node->uuid() == uuid) return node;
        for (const auto& ch : node->children()) {
            if (auto found = findInstanceByUuid(ch, uuid)) return found;
        }
        return nullptr;
    }

    template <typename T>
    static void appendRaw(std::vector<std::uint8_t>& buf, const T& val) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&val);
        buf.insert(buf.end(), bytes, bytes + sizeof(T));
    }

    static void appendString(std::vector<std::uint8_t>& buf, const std::string& str) {
        std::uint16_t len = static_cast<std::uint16_t>(str.size());
        appendRaw(buf, len);
        buf.insert(buf.end(), str.begin(), str.end());
    }
};

} // namespace SpaceEngine::Network