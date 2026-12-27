// File: Engine/Scene/DataModel/DataModel.hpp
#pragma once

#include "../../Core/MathAndVulkanRAII.hpp"
#include <string>
#include <vector>
#include <memory>
#include <variant>
#include <unordered_map>
#include <functional>

namespace SpaceEngine::Scene {

using namespace SpaceEngine::Core;

using PropertyValue = std::variant<bool, int, float, std::string, Vec3>;

struct PropertyDescriptor {
    std::string name;
    std::function<PropertyValue()> getter;
    std::function<void(const PropertyValue&)> setter;
};

class Instance : public std::enable_shared_from_this<Instance> {
public:
    Instance(std::string name, std::string className, std::uint64_t uuid)
        : m_name(std::move(name)), m_className(std::move(className)), m_uuid(uuid) {
        registerProperty("Name",
            [this]() -> PropertyValue { return m_name; },
            [this](const PropertyValue& v) { if (auto* s = std::get_if<std::string>(&v)) m_name = *s; });
    }

    virtual ~Instance() = default;

    void setParent(const std::shared_ptr<Instance>& newParent) {
        if (auto old = m_parent.lock()) {
            auto& ch = old->m_children;
            ch.erase(std::remove_if(ch.begin(), ch.end(),
                [this](const std::shared_ptr<Instance>& c) { return c.get() == this; }), ch.end());
        }
        m_parent = newParent;
        if (newParent) {
            newParent->m_children.push_back(shared_from_this());
        }
    }

    std::shared_ptr<Instance> findFirstChild(const std::string& childName) const {
        for (const auto& c : m_children) {
            if (c->name() == childName) return c;
        }
        return nullptr;
    }

    const std::string& name() const { return m_name; }
    void setName(const std::string& n) { m_name = n; }
    const std::string& className() const { return m_className; }
    std::uint64_t uuid() const { return m_uuid; }
    std::shared_ptr<Instance> parent() const { return m_parent.lock(); }
    const std::vector<std::shared_ptr<Instance>>& children() const { return m_children; }
    const std::vector<PropertyDescriptor>& properties() const { return m_properties; }

    bool removeChildByUuid(std::uint64_t targetUuid) {
        auto it = std::find_if(m_children.begin(), m_children.end(),
            [targetUuid](const std::shared_ptr<Instance>& c) { return c && c->uuid() == targetUuid; });
        if (it != m_children.end()) {
            (*it)->m_parent.reset();
            m_children.erase(it);
            return true;
        }
        for (const auto& c : m_children) {
            if (c && c->removeChildByUuid(targetUuid)) {
                return true;
            }
        }
        return false;
    }

    std::shared_ptr<Instance> findByUuid(std::uint64_t targetUuid) {
        if (m_uuid == targetUuid) return shared_from_this();
        for (const auto& c : m_children) {
            if (c) {
                if (auto found = c->findByUuid(targetUuid)) return found;
            }
        }
        return nullptr;
    }

    void clearChildren() {
        for (auto& c : m_children) {
            if (c) c->m_parent.reset();
        }
        m_children.clear();
    }

    bool setProperty(const std::string& propName, const PropertyValue& val) {
        for (const auto& prop : m_properties) {
            if (prop.name == propName) {
                prop.setter(val);
                return true;
            }
        }
        return false;
    }

    PropertyValue getProperty(const std::string& propName) const {
        for (const auto& prop : m_properties) {
            if (prop.name == propName) return prop.getter();
        }
        return std::string{};
    }

protected:
    void registerProperty(const std::string& propName,
                          std::function<PropertyValue()> getter,
                          std::function<void(const PropertyValue&)> setter) {
        m_properties.push_back({propName, std::move(getter), std::move(setter)});
    }

private:
    std::string m_name;
    std::string m_className;
    std::uint64_t m_uuid = 0;
    std::weak_ptr<Instance> m_parent;
    std::vector<std::shared_ptr<Instance>> m_children;
    std::vector<PropertyDescriptor> m_properties;
};

// Замени класс PartInstance внутри Engine/Scene/DataModel/DataModel.hpp на этот:
class PartInstance : public Instance {
public:
    PartInstance(std::string name, std::uint64_t uuid)
        : Instance(std::move(name), "Part", uuid) {
        registerProperty("Shape",
            [this]() -> PropertyValue { return m_shape; },
            [this](const PropertyValue& v) { if (auto* s = std::get_if<std::string>(&v)) m_shape = *s; });
        registerProperty("Position",
            [this]() -> PropertyValue { return m_position; },
            [this](const PropertyValue& v) { if (auto* p = std::get_if<Vec3>(&v)) m_position = *p; });
        registerProperty("Rotation",
            [this]() -> PropertyValue { return m_rotation; },
            [this](const PropertyValue& v) { if (auto* r = std::get_if<Vec3>(&v)) m_rotation = *r; });
        registerProperty("Size",
            [this]() -> PropertyValue { return m_size; },
            [this](const PropertyValue& v) { if (auto* s = std::get_if<Vec3>(&v)) m_size = *s; });
        registerProperty("Color",
            [this]() -> PropertyValue { return m_color; },
            [this](const PropertyValue& v) { if (auto* c = std::get_if<Vec3>(&v)) m_color = *c; });
        registerProperty("Anchored",
            [this]() -> PropertyValue { return m_anchored; },
            [this](const PropertyValue& v) { if (auto* b = std::get_if<bool>(&v)) m_anchored = *b; });
        registerProperty("Roughness",
            [this]() -> PropertyValue { return m_roughness; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_roughness = std::clamp(*f, 0.04f, 1.0f);
                }
            });
        registerProperty("LayerOrder",
            [this]() -> PropertyValue { return m_layerOrder; },
            [this](const PropertyValue& v) {
                if (auto* i = std::get_if<int>(&v)) {
                    m_layerOrder = std::clamp(*i, -100, 100);
                }
            });
        registerProperty("Metallic",
            [this]() -> PropertyValue { return m_metallic; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_metallic = std::clamp(*f, 0.0f, 1.0f);
                }
            });
        registerProperty("AO",
            [this]() -> PropertyValue { return m_ao; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_ao = std::clamp(*f, 0.0f, 1.0f);
                }
            });
        registerProperty("EmissiveColor",
            [this]() -> PropertyValue { return m_emissiveColor; },
            [this](const PropertyValue& v) {
                if (auto* c = std::get_if<Vec3>(&v)) setEmissiveColor(*c);
            });
        registerProperty("EmissiveStrength",
            [this]() -> PropertyValue { return m_emissiveStrength; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_emissiveStrength = std::clamp(*f, 0.0f, 20.0f);
                }
            });
        registerProperty("NormalMapPath",
            [this]() -> PropertyValue { return m_normalMapPath; },
            [this](const PropertyValue& v) {
                if (auto* s = std::get_if<std::string>(&v)) m_normalMapPath = *s;
            });
        registerProperty("NormalStrength",
            [this]() -> PropertyValue { return m_normalStrength; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_normalStrength = std::clamp(*f, 0.0f, 2.0f);
                }
            });
    }

    Vec3 position() const { return m_position; }
    void setPosition(const Vec3& p) { m_position = p; }

    Vec3 rotation() const { return m_rotation; }
    void setRotation(const Vec3& r) { m_rotation = r; }

    Vec3 size() const { return m_size; }
    void setSize(const Vec3& s) { m_size = Vec3::max(s, Vec3{0.2f, 0.2f, 0.2f}); }

    Vec3 color() const { return m_color; }
    void setColor(const Vec3& c) {
        m_color = {
            std::clamp(c.x, 0.0f, 1.0f),
            std::clamp(c.y, 0.0f, 1.0f),
            std::clamp(c.z, 0.0f, 1.0f)
        };
    }

    bool anchored() const { return m_anchored; }
    void setAnchored(bool a) { m_anchored = a; }

    float roughness() const { return m_roughness; }
    void setRoughness(float r) { m_roughness = std::clamp(r, 0.04f, 1.0f); }

    float metallic() const { return m_metallic; }
    void setMetallic(float m) { m_metallic = std::clamp(m, 0.0f, 1.0f); }

    float ao() const { return m_ao; }
    void setAo(float a) { m_ao = std::clamp(a, 0.0f, 1.0f); }

    Vec3 emissiveColor() const { return m_emissiveColor; }
    void setEmissiveColor(const Vec3& c) {
        m_emissiveColor = {
            std::clamp(c.x, 0.0f, 1.0f),
            std::clamp(c.y, 0.0f, 1.0f),
            std::clamp(c.z, 0.0f, 1.0f)
        };
    }

    float emissiveStrength() const { return m_emissiveStrength; }
    void setEmissiveStrength(float s) { m_emissiveStrength = std::clamp(s, 0.0f, 20.0f); }

    const std::string& normalMapPath() const { return m_normalMapPath; }
    void setNormalMapPath(const std::string& p) { m_normalMapPath = p; }

    float normalStrength() const { return m_normalStrength; }
    void setNormalStrength(float s) { m_normalStrength = std::clamp(s, 0.0f, 2.0f); }

    int layerOrder() const { return m_layerOrder; }
    void setLayerOrder(int layer) { m_layerOrder = std::clamp(layer, -100, 100); }

    const std::string& shape() const { return m_shape; }
    void setShape(const std::string& s) { m_shape = s; }

    int scriptLanguage() const { return m_scriptLanguage; }
    void setScriptLanguage(int lang) { m_scriptLanguage = std::clamp(lang, 0, 3); }

    const std::string& scriptPath() const { return m_scriptPath; }
    void setScriptPath(const std::string& path) { m_scriptPath = path; }

    bool scriptEnabled() const { return m_scriptEnabled; }
    void setScriptEnabled(bool enabled) { m_scriptEnabled = enabled; }

    // NetworkObject component (Roblox-style replication)
    std::uint64_t netId() const { return m_netId != 0 ? m_netId : uuid(); }
    void setNetId(std::uint64_t id) { m_netId = id; }

    std::uint32_t ownerPeerId() const { return m_ownerPeerId; }
    void setOwnerPeerId(std::uint32_t peer) { m_ownerPeerId = peer; }

    bool replicateTransform() const { return m_replicateTransform; }
    void setReplicateTransform(bool r) { m_replicateTransform = r; }

    bool replicateProperties() const { return m_replicateProperties; }
    void setReplicateProperties(bool r) { m_replicateProperties = r; }

    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec3 accumulatedForce{0.0f, 0.0f, 0.0f};

private:
    std::string m_shape = "Cube";
    Vec3 m_position{0.0f, 2.0f, 0.0f};
    Vec3 m_rotation{0.0f, 0.0f, 0.0f};
    Vec3 m_size{2.0f, 2.0f, 2.0f};
    Vec3 m_color{0.63f, 0.64f, 0.65f};
    bool m_anchored = false;
    float m_roughness = 0.35f;
    float m_metallic = 0.0f;
    float m_ao = 1.0f;
    Vec3 m_emissiveColor{0.0f, 0.0f, 0.0f};
    float m_emissiveStrength = 0.0f;
    std::string m_normalMapPath;
    float m_normalStrength = 1.0f;
    int m_layerOrder = 0;
    int m_scriptLanguage = 0; // 0=None, 1=Cpp, 2=Python, 3=CSharp
    std::string m_scriptPath;
    bool m_scriptEnabled = true;
    std::uint64_t m_netId = 0;
    std::uint32_t m_ownerPeerId = 0;
    bool m_replicateTransform = true;
    bool m_replicateProperties = true;
};

class LightInstance : public Instance {
public:
    LightInstance(std::string name, std::uint64_t uuid, int lightType = 1)
        : Instance(std::move(name), "Light", uuid), m_lightType(std::clamp(lightType, 0, 2)) {
        registerProperty("LightType",
            [this]() -> PropertyValue { return m_lightType; },
            [this](const PropertyValue& v) { if (auto* i = std::get_if<int>(&v)) setLightType(*i); });
        registerProperty("Position",
            [this]() -> PropertyValue { return m_position; },
            [this](const PropertyValue& v) { if (auto* p = std::get_if<Vec3>(&v)) m_position = *p; });
        registerProperty("Direction",
            [this]() -> PropertyValue { return m_direction; },
            [this](const PropertyValue& v) { if (auto* d = std::get_if<Vec3>(&v)) setDirection(*d); });
        registerProperty("Color",
            [this]() -> PropertyValue { return m_color; },
            [this](const PropertyValue& v) { if (auto* c = std::get_if<Vec3>(&v)) setColor(*c); });
        registerProperty("Intensity",
            [this]() -> PropertyValue { return m_intensity; },
            [this](const PropertyValue& v) { if (auto* f = std::get_if<float>(&v)) setIntensity(*f); });
        registerProperty("Range",
            [this]() -> PropertyValue { return m_range; },
            [this](const PropertyValue& v) { if (auto* f = std::get_if<float>(&v)) setRange(*f); });
        registerProperty("Enabled",
            [this]() -> PropertyValue { return m_enabled; },
            [this](const PropertyValue& v) { if (auto* b = std::get_if<bool>(&v)) m_enabled = *b; });
    }

    int lightType() const { return m_lightType; }
    void setLightType(int t) { m_lightType = std::clamp(t, 0, 2); }

    Vec3 position() const { return m_position; }
    void setPosition(const Vec3& p) { m_position = p; }

    Vec3 direction() const { return m_direction; }
    void setDirection(const Vec3& d) {
        const float len = d.length();
        m_direction = (len > 1e-4f) ? (d * (1.0f / len)) : Vec3{0.0f, -1.0f, 0.0f};
    }

    Vec3 color() const { return m_color; }
    void setColor(const Vec3& c) {
        m_color = {
            std::clamp(c.x, 0.0f, 1.0f),
            std::clamp(c.y, 0.0f, 1.0f),
            std::clamp(c.z, 0.0f, 1.0f)
        };
    }

    float intensity() const { return m_intensity; }
    void setIntensity(float i) { m_intensity = std::clamp(i, 0.0f, 50.0f); }

    float range() const { return m_range; }
    void setRange(float r) { m_range = std::clamp(r, 0.5f, 200.0f); }

    float innerConeDeg() const { return m_innerConeDeg; }
    void setInnerConeDeg(float d) {
        m_innerConeDeg = std::clamp(d, 1.0f, 85.0f);
        if (m_outerConeDeg < m_innerConeDeg + 1.0f) m_outerConeDeg = std::clamp(m_innerConeDeg + 1.0f, 2.0f, 89.0f);
    }

    float outerConeDeg() const { return m_outerConeDeg; }
    void setOuterConeDeg(float d) {
        m_outerConeDeg = std::clamp(d, 2.0f, 89.0f);
        if (m_innerConeDeg > m_outerConeDeg - 1.0f) m_innerConeDeg = std::clamp(m_outerConeDeg - 1.0f, 1.0f, 85.0f);
    }

    bool enabled() const { return m_enabled; }
    void setEnabled(bool e) { m_enabled = e; }

private:
    int m_lightType = 1; // 0=Directional, 1=Point, 2=Spot
    Vec3 m_position{0.0f, 6.0f, 0.0f};
    Vec3 m_direction{0.0f, -1.0f, 0.0f};
    Vec3 m_color{1.0f, 0.94f, 0.84f};
    float m_intensity = 8.0f;
    float m_range = 20.0f;
    float m_innerConeDeg = 20.0f;
    float m_outerConeDeg = 35.0f;
    bool m_enabled = true;
};

class LightingService : public Instance {
public:
    explicit LightingService(std::uint64_t uuid) : Instance("Lighting", "Lighting", uuid) {
        registerProperty("ClockTime",
            [this]() -> PropertyValue { return m_clockTime; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_clockTime = std::clamp(*f, 0.0f, 24.0f);
                }
            });
        registerProperty("Brightness",
            [this]() -> PropertyValue { return m_brightness; },
            [this](const PropertyValue& v) {
                if (auto* f = std::get_if<float>(&v)) {
                    m_brightness = std::clamp(*f, 0.0f, 8.0f);
                }
            });
        registerProperty("SDF_GI_Enabled",
            [this]() -> PropertyValue { return m_sdfGiEnabled; },
            [this](const PropertyValue& v) { if (auto* b = std::get_if<bool>(&v)) m_sdfGiEnabled = *b; });
    }

    float clockTime() const { return m_clockTime; }
    void setClockTime(float t) { m_clockTime = std::clamp(t, 0.0f, 24.0f); }

    float brightness() const { return m_brightness; }
    void setBrightness(float b) { m_brightness = std::clamp(b, 0.0f, 8.0f); }

    bool sdfGiEnabled() const { return m_sdfGiEnabled; }
    void setSdfGiEnabled(bool enabled) { m_sdfGiEnabled = enabled; }

private:
    float m_clockTime = 14.5f;
    float m_brightness = 2.0f;
    bool m_sdfGiEnabled = true;
};

class DataModelRoot : public Instance {
public:
    DataModelRoot() : Instance("Game", "DataModel", 1) {}

    void initializeCoreServices() {
        clearChildren();
        m_nextUuid = 1000;

        m_workspace = std::make_shared<Instance>("Workspace", "Workspace", 2);
        m_workspace->setParent(shared_from_this());

        m_lighting = std::make_shared<LightingService>(3);
        m_lighting->setParent(shared_from_this());

        m_replicatedStorage = std::make_shared<Instance>("ReplicatedStorage", "ReplicatedStorage", 4);
        m_replicatedStorage->setParent(shared_from_this());

        m_players = std::make_shared<Instance>("Players", "Players", 5);
        m_players->setParent(shared_from_this());

        m_serverStorage = std::make_shared<Instance>("ServerStorage", "ServerStorage", 6);
        m_serverStorage->setParent(shared_from_this());
    }

    std::uint64_t allocateUuid() {
        while (findByUuid(m_nextUuid) != nullptr) {
            ++m_nextUuid;
        }
        return m_nextUuid++;
    }

    void registerExistingUuid(std::uint64_t usedUuid) {
        if (usedUuid >= m_nextUuid) {
            m_nextUuid = usedUuid + 1;
        }
    }

    std::shared_ptr<Instance> workspace() const { return m_workspace; }
    std::shared_ptr<LightingService> lighting() const { return m_lighting; }
    std::shared_ptr<Instance> replicatedStorage() const { return m_replicatedStorage; }
    std::shared_ptr<Instance> players() const { return m_players; }
    std::shared_ptr<Instance> serverStorage() const { return m_serverStorage; }

private:
    std::shared_ptr<Instance> m_workspace;
    std::shared_ptr<LightingService> m_lighting;
    std::shared_ptr<Instance> m_replicatedStorage;
    std::shared_ptr<Instance> m_players;
    std::shared_ptr<Instance> m_serverStorage;
    std::uint64_t m_nextUuid = 1000;
};

} // namespace SpaceEngine::Scene