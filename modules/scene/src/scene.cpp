#include "sakura/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace sakura::scene {
namespace {

using Json = nlohmann::json;

constexpr const char* scene_format = "sakura.scene";

class TemporaryFile {
 public:
  explicit TemporaryFile(std::filesystem::path path) : path_(std::move(path)) {}
  ~TemporaryFile() {
    if (!path_.empty()) {
      std::error_code error;
      std::filesystem::remove(path_, error);
    }
  }

  TemporaryFile(const TemporaryFile&) = delete;
  TemporaryFile& operator=(const TemporaryFile&) = delete;

  const std::filesystem::path& path() const noexcept {
    return path_;
  }

  void release() noexcept {
    path_.clear();
  }

 private:
  std::filesystem::path path_;
};

void require_object(const Json& value, const char* context) {
  if (!value.is_object()) {
    throw SceneError(std::string(context) + " must be a JSON object");
  }
}

void require_array(const Json& value, const char* context) {
  if (!value.is_array()) {
    throw SceneError(std::string(context) + " must be a JSON array");
  }
}

void reject_unknown_fields(const Json& object,
                           std::initializer_list<const char*> allowed,
                           const char* context) {
  for (auto it = object.begin(); it != object.end(); ++it) {
    bool known = false;
    for (const char* field : allowed) {
      if (it.key() == field) {
        known = true;
        break;
      }
    }
    if (!known) {
      throw SceneError(std::string("unknown ") + context + " field '" + it.key() + "'");
    }
  }
}

Entity parse_entity_id(const Json& value) {
  if (!value.is_number_integer() && !value.is_number_unsigned()) {
    throw SceneError("entity id must be a non-negative integer");
  }

  std::uint64_t raw = 0;
  if (value.is_number_unsigned()) {
    raw = value.get<std::uint64_t>();
  } else {
    const auto signed_value = value.get<std::int64_t>();
    if (signed_value < 0) {
      throw SceneError("entity id must be a non-negative integer");
    }
    raw = static_cast<std::uint64_t>(signed_value);
  }

  if (raw > static_cast<std::uint64_t>(std::numeric_limits<EntityId>::max())) {
    throw SceneError("entity id exceeds the EnTT identifier range");
  }
  return static_cast<Entity>(static_cast<EntityId>(raw));
}

float parse_float(const Json& value, const char* field) {
  if (!value.is_number()) {
    throw SceneError(std::string(field) + " must contain numbers");
  }
  const float result = value.get<float>();
  if (!std::isfinite(result)) {
    throw SceneError(std::string(field) + " must contain finite numbers");
  }
  return result;
}

glm::vec3 parse_vec3(const Json& value, const char* field) {
  require_array(value, field);
  if (value.size() != 3U) {
    throw SceneError(std::string(field) + " must have three elements");
  }
  return {parse_float(value.at(0), field), parse_float(value.at(1), field), parse_float(value.at(2), field)};
}

glm::vec2 parse_vec2(const Json& value, const char* field) {
  require_array(value, field);
  if (value.size() != 2U) {
    throw SceneError(std::string(field) + " must have two elements");
  }
  return {parse_float(value.at(0), field), parse_float(value.at(1), field)};
}

glm::vec4 parse_vec4(const Json& value, const char* field) {
  require_array(value, field);
  if (value.size() != 4U) {
    throw SceneError(std::string(field) + " must have four elements");
  }
  return {parse_float(value.at(0), field), parse_float(value.at(1), field),
          parse_float(value.at(2), field), parse_float(value.at(3), field)};
}

glm::quat parse_quaternion(const Json& value) {
  require_array(value, "transform.rotation");
  if (value.size() != 4U) {
    throw SceneError("transform.rotation must have four elements in x, y, z, w order");
  }
  // JSON uses x, y, z, w; GLM's constructor uses w, x, y, z.
  return {parse_float(value.at(3), "transform.rotation"),
          parse_float(value.at(0), "transform.rotation"),
          parse_float(value.at(1), "transform.rotation"),
          parse_float(value.at(2), "transform.rotation")};
}

Json vec3_to_json(const glm::vec3& value) {
  Json result = Json::array();
  result.push_back(value.x);
  result.push_back(value.y);
  result.push_back(value.z);
  return result;
}

Json vec2_to_json(const glm::vec2& value) {
  Json result = Json::array();
  result.push_back(value.x);
  result.push_back(value.y);
  return result;
}

Json vec4_to_json(const glm::vec4& value) {
  Json result = Json::array();
  result.push_back(value.x);
  result.push_back(value.y);
  result.push_back(value.z);
  result.push_back(value.w);
  return result;
}

Json quaternion_to_json(const glm::quat& value) {
  Json result = Json::array();
  result.push_back(value.x);
  result.push_back(value.y);
  result.push_back(value.z);
  result.push_back(value.w);
  return result;
}

Json transform_to_json(const Transform& transform) {
  return {{"position", vec3_to_json(transform.position)},
          {"rotation", quaternion_to_json(transform.rotation)},
          {"scale", vec3_to_json(transform.scale)}};
}

bool parse_bool(const Json& value, const char* field) {
  if (!value.is_boolean()) {
    throw SceneError(std::string(field) + " must be a boolean");
  }
  return value.get<bool>();
}

void validate_audio_source(const AudioSource& source) {
  if (!std::isfinite(source.volume) || source.volume < 0.0F || source.volume > 1.0F ||
      !std::isfinite(source.reference_distance) || source.reference_distance <= 0.0F ||
      !std::isfinite(source.max_distance) || source.max_distance < source.reference_distance ||
      !std::isfinite(source.rolloff) || source.rolloff < 0.0F) {
    throw SceneError("audio source settings must be finite and have valid gain/distance ranges");
  }
}

AudioSource parse_audio_source(const Json& value) {
  require_object(value, "entity audio_source");
  reject_unknown_fields(value,
                        {"clip_path", "looping", "playing", "volume", "reference_distance",
                         "max_distance", "rolloff"},
                        "audio_source");
  AudioSource source;
  if (!value.at("clip_path").is_string()) {
    throw SceneError("audio_source.clip_path must be a string");
  }
  source.clip_path = value.at("clip_path").get<std::string>();
  source.looping = parse_bool(value.at("looping"), "audio_source.looping");
  source.playing = parse_bool(value.at("playing"), "audio_source.playing");
  source.volume = parse_float(value.at("volume"), "audio_source.volume");
  source.reference_distance =
      parse_float(value.at("reference_distance"), "audio_source.reference_distance");
  source.max_distance = parse_float(value.at("max_distance"), "audio_source.max_distance");
  source.rolloff = parse_float(value.at("rolloff"), "audio_source.rolloff");
  validate_audio_source(source);
  return source;
}

Json audio_source_to_json(const AudioSource& source) {
  validate_audio_source(source);
  return {{"clip_path", source.clip_path},
          {"looping", source.looping},
          {"playing", source.playing},
          {"volume", source.volume},
          {"reference_distance", source.reference_distance},
          {"max_distance", source.max_distance},
          {"rolloff", source.rolloff}};
}

AudioListener parse_audio_listener(const Json& value) {
  require_object(value, "entity audio_listener");
  reject_unknown_fields(value, {"active"}, "audio_listener");
  return AudioListener{parse_bool(value.at("active"), "audio_listener.active")};
}

Json audio_listener_to_json(const AudioListener& listener) {
  return {{"active", listener.active}};
}

bool finite_vec3(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite_vec4(const glm::vec4& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
         std::isfinite(value.w);
}

void validate_mesh(const MeshComponent& mesh) {
  if (mesh.vertices.empty() || mesh.indices.empty() || mesh.indices.size() % 3U != 0U) {
    throw SceneError("mesh requires vertices and a non-empty triangle index list");
  }
  for (const RenderVertex& vertex : mesh.vertices) {
    if (!finite_vec3(vertex.position) || !finite_vec3(vertex.normal) ||
        !std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) {
      throw SceneError("mesh vertex attributes must be finite");
    }
  }
  for (const std::uint32_t index : mesh.indices) {
    if (index >= mesh.vertices.size()) {
      throw SceneError("mesh index is outside the vertex array");
    }
  }
}

void validate_material(const MaterialComponent& material) {
  if (!finite_vec4(material.base_color) || !finite_vec3(material.emissive) ||
      !std::isfinite(material.roughness) || !std::isfinite(material.metallic) ||
      material.base_color.x < 0.0F || material.base_color.y < 0.0F ||
      material.base_color.z < 0.0F || material.base_color.a < 0.0F ||
      material.base_color.a > 1.0F || material.emissive.x < 0.0F ||
      material.emissive.y < 0.0F || material.emissive.z < 0.0F ||
      material.roughness < 0.0F || material.roughness > 1.0F || material.metallic < 0.0F ||
      material.metallic > 1.0F) {
    throw SceneError("material color/PBR values must be finite and in valid ranges");
  }
}

void validate_camera(const CameraComponent& camera) {
  constexpr float pi = 3.14159265358979323846F;
  if (!std::isfinite(camera.field_of_view_y) || !std::isfinite(camera.aspect_ratio) ||
      !std::isfinite(camera.near_plane) || !std::isfinite(camera.far_plane) ||
      camera.field_of_view_y <= 0.0F || camera.field_of_view_y >= pi ||
      camera.aspect_ratio < 0.0F || camera.near_plane <= 0.0F ||
      camera.far_plane <= camera.near_plane) {
    throw SceneError("camera projection values are invalid");
  }
}

std::uint32_t parse_index(const Json& value, std::size_t vertex_count) {
  if (!value.is_number_integer() && !value.is_number_unsigned()) {
    throw SceneError("mesh indices must be non-negative integers");
  }
  std::uint64_t raw = 0;
  if (value.is_number_unsigned()) {
    raw = value.get<std::uint64_t>();
  } else {
    const auto signed_value = value.get<std::int64_t>();
    if (signed_value < 0) {
      throw SceneError("mesh indices must be non-negative integers");
    }
    raw = static_cast<std::uint64_t>(signed_value);
  }
  if (raw >= vertex_count || raw > std::numeric_limits<std::uint32_t>::max()) {
    throw SceneError("mesh index is outside the vertex array");
  }
  return static_cast<std::uint32_t>(raw);
}

MeshComponent parse_mesh(const Json& value) {
  require_object(value, "entity mesh");
  reject_unknown_fields(value, {"vertices", "indices", "visible"}, "mesh");
  require_array(value.at("vertices"), "mesh.vertices");
  require_array(value.at("indices"), "mesh.indices");
  MeshComponent mesh;
  mesh.visible = parse_bool(value.at("visible"), "mesh.visible");
  for (const auto& vertex_json : value.at("vertices")) {
    require_object(vertex_json, "mesh vertex");
    reject_unknown_fields(vertex_json, {"position", "normal", "uv"}, "mesh vertex");
    RenderVertex vertex;
    vertex.position = parse_vec3(vertex_json.at("position"), "mesh.vertex.position");
    vertex.normal = parse_vec3(vertex_json.at("normal"), "mesh.vertex.normal");
    vertex.uv = parse_vec2(vertex_json.at("uv"), "mesh.vertex.uv");
    mesh.vertices.push_back(vertex);
  }
  for (const auto& index : value.at("indices")) {
    mesh.indices.push_back(parse_index(index, mesh.vertices.size()));
  }
  validate_mesh(mesh);
  return mesh;
}

Json mesh_to_json(const MeshComponent& mesh) {
  validate_mesh(mesh);
  Json vertices = Json::array();
  for (const RenderVertex& vertex : mesh.vertices) {
    vertices.push_back({{"position", vec3_to_json(vertex.position)},
                        {"normal", vec3_to_json(vertex.normal)},
                        {"uv", vec2_to_json(vertex.uv)}});
  }
  Json indices = Json::array();
  for (const std::uint32_t index : mesh.indices) {
    indices.push_back(index);
  }
  return {{"vertices", std::move(vertices)}, {"indices", std::move(indices)},
          {"visible", mesh.visible}};
}

MaterialComponent parse_material(const Json& value) {
  require_object(value, "entity material");
  reject_unknown_fields(value,
                        {"base_color", "emissive", "roughness", "metallic", "double_sided",
                         "unlit"},
                        "material");
  MaterialComponent material;
  material.base_color = parse_vec4(value.at("base_color"), "material.base_color");
  material.emissive = parse_vec3(value.at("emissive"), "material.emissive");
  material.roughness = parse_float(value.at("roughness"), "material.roughness");
  material.metallic = parse_float(value.at("metallic"), "material.metallic");
  material.double_sided = parse_bool(value.at("double_sided"), "material.double_sided");
  material.unlit = parse_bool(value.at("unlit"), "material.unlit");
  validate_material(material);
  return material;
}

Json material_to_json(const MaterialComponent& material) {
  validate_material(material);
  return {{"base_color", vec4_to_json(material.base_color)},
          {"emissive", vec3_to_json(material.emissive)},
          {"roughness", material.roughness},
          {"metallic", material.metallic},
          {"double_sided", material.double_sided},
          {"unlit", material.unlit}};
}

CameraComponent parse_camera(const Json& value) {
  require_object(value, "entity camera");
  reject_unknown_fields(value,
                        {"field_of_view_y", "aspect_ratio", "near_plane", "far_plane", "active"},
                        "camera");
  CameraComponent camera;
  camera.field_of_view_y = parse_float(value.at("field_of_view_y"), "camera.field_of_view_y");
  camera.aspect_ratio = parse_float(value.at("aspect_ratio"), "camera.aspect_ratio");
  camera.near_plane = parse_float(value.at("near_plane"), "camera.near_plane");
  camera.far_plane = parse_float(value.at("far_plane"), "camera.far_plane");
  camera.active = parse_bool(value.at("active"), "camera.active");
  validate_camera(camera);
  return camera;
}

Json camera_to_json(const CameraComponent& camera) {
  validate_camera(camera);
  return {{"field_of_view_y", camera.field_of_view_y},
          {"aspect_ratio", camera.aspect_ratio},
          {"near_plane", camera.near_plane},
          {"far_plane", camera.far_plane},
          {"active", camera.active}};
}

}  // namespace

Scene::Scene() : name_("Untitled") {}

Scene::Scene(std::string name) : name_(std::move(name)) {}

Entity Scene::create_entity(std::string name) {
  const auto entity = registry_.create();
  if (!name.empty()) {
    try {
      registry_.emplace<Name>(entity, Name{std::move(name)});
    } catch (...) {
      registry_.destroy(entity);
      throw;
    }
  }
  return entity;
}

bool Scene::destroy_entity(Entity entity) {
  if (!valid(entity)) {
    return false;
  }
  // Do not leave child components pointing at a destroyed entity.
  for (const auto child : children_of(entity)) {
    set_parent(child, null_entity);
  }
  registry_.destroy(entity);
  return true;
}

void Scene::clear() {
  registry_.clear();
}

bool Scene::valid(Entity entity) const {
  return entity != entt::null && entity != entt::tombstone && registry_.valid(entity);
}

std::size_t Scene::entity_count() const {
  return entities().size();
}

std::vector<Entity> Scene::entities() const {
  std::vector<Entity> result;
  const auto* storage = registry_.storage<entt::entity>();
  if (storage != nullptr) {
    for (const auto entity : *storage) {
      if (valid(entity)) {
        result.push_back(entity);
      }
    }
  }
  return result;
}

void Scene::set_parent(Entity child, Entity parent) {
  require_valid(child);
  if (parent == null_entity) {
    (void)remove_component<Parent>(child);
    return;
  }

  require_valid(parent);
  if (would_create_cycle(child, parent)) {
    throw SceneError("parent relationship would create a cycle");
  }
  if (has_component<Parent>(child)) {
    get_component<Parent>(child).value = parent;
  } else {
    add_component<Parent>(child, Parent{parent});
  }
}

Entity Scene::parent_of(Entity entity) const {
  require_valid(entity);
  const auto* parent = registry_.try_get<Parent>(entity);
  return parent == nullptr ? null_entity : parent->value;
}

std::vector<Entity> Scene::children_of(Entity entity) const {
  require_valid(entity);
  std::vector<Entity> result;
  for (const auto candidate : entities()) {
    const auto* parent = registry_.try_get<Parent>(candidate);
    if (parent != nullptr && parent->value == entity) {
      result.push_back(candidate);
    }
  }
  std::sort(result.begin(), result.end(), [](Entity lhs, Entity rhs) {
    return entt::to_integral(lhs) < entt::to_integral(rhs);
  });
  return result;
}

std::vector<Entity> Scene::descendants_of(Entity entity) const {
  require_valid(entity);
  std::vector<Entity> result;
  std::vector<Entity> pending = children_of(entity);
  std::unordered_set<EntityId> visited;
  for (std::size_t index = 0; index < pending.size(); ++index) {
    const auto current = pending[index];
    const auto id = entt::to_integral(current);
    if (!visited.insert(id).second) {
      continue;
    }
    result.push_back(current);
    const auto children = children_of(current);
    pending.insert(pending.end(), children.begin(), children.end());
  }
  return result;
}

bool Scene::would_create_cycle(Entity child, Entity parent) const {
  Entity current = parent;
  std::size_t remaining = entity_count() + 1U;
  while (current != null_entity) {
    if (current == child) {
      return true;
    }
    if (remaining-- == 0U) {
      throw SceneError("cycle detected in entity hierarchy");
    }
    require_valid(current);
    current = parent_of(current);
  }
  return false;
}

void Scene::require_valid(Entity entity) const {
  if (!valid(entity)) {
    throw SceneError("invalid entity identifier");
  }
}

Entity Scene::create_entity_with_id(Entity requested) {
  if (requested == entt::null || requested == entt::tombstone) {
    throw SceneError("null and tombstone entity identifiers are not valid scene entities");
  }
  if (registry_.valid(requested)) {
    throw SceneError("duplicate entity identifier in scene JSON");
  }

  const auto created = registry_.create(requested);
  if (created != requested) {
    throw SceneError("could not preserve the requested entity identifier");
  }
  return created;
}

const std::string& Scene::name() const noexcept {
  return name_;
}

void Scene::set_name(std::string name) {
  name_ = std::move(name);
}

void Scene::ensure_serializable() const {
  for (const auto& [type, present] : component_presence_) {
    if (present(registry_)) {
      throw SceneError("component type '" + std::string(type.name()) + "' has no JSON serializer");
    }
  }
}

Scene::Json Scene::to_json() const {
  ensure_serializable();
  Json root = {{"format", scene_format},
               {"version", serialization_version},
               {"name", name_},
               {"entities", Json::array()}};

  const auto* storage = registry_.storage<entt::entity>();
  if (storage != nullptr) {
    for (const auto entity : *storage) {
      if (!valid(entity)) {
        continue;
      }
      Json item = {{"id", static_cast<std::uint64_t>(entt::to_integral(entity))}};
      if (const auto* name = registry_.try_get<Name>(entity); name != nullptr) {
        item["name"] = name->value;
      }
      if (const auto* transform = registry_.try_get<Transform>(entity); transform != nullptr) {
        item["transform"] = transform_to_json(*transform);
      }
      if (const auto* parent = registry_.try_get<Parent>(entity); parent != nullptr && parent->value != null_entity) {
        if (!valid(parent->value)) {
          throw SceneError("entity hierarchy contains an invalid parent reference");
        }
        if (would_create_cycle(entity, parent->value)) {
          throw SceneError("entity hierarchy contains a cycle");
        }
        item["parent"] = static_cast<std::uint64_t>(entt::to_integral(parent->value));
      }
      if (const auto* source = registry_.try_get<AudioSource>(entity); source != nullptr) {
        item["audio_source"] = audio_source_to_json(*source);
      }
      if (const auto* listener = registry_.try_get<AudioListener>(entity); listener != nullptr) {
        item["audio_listener"] = audio_listener_to_json(*listener);
      }
      if (const auto* mesh = registry_.try_get<MeshComponent>(entity); mesh != nullptr) {
        item["mesh"] = mesh_to_json(*mesh);
      }
      if (const auto* material = registry_.try_get<MaterialComponent>(entity);
          material != nullptr) {
        item["material"] = material_to_json(*material);
      }
      if (const auto* camera = registry_.try_get<CameraComponent>(entity); camera != nullptr) {
        item["camera"] = camera_to_json(*camera);
      }
      root["entities"].push_back(std::move(item));
    }
  }
  return root;
}

Scene Scene::from_json(const Json& root) {
  try {
    require_object(root, "scene");
    reject_unknown_fields(root, {"format", "version", "name", "entities"}, "scene");
    if (!root.at("format").is_string() || root.at("format").get<std::string>() != scene_format) {
      throw SceneError("scene format must be 'sakura.scene'");
    }
    const auto& version = root.at("version");
    if ((!version.is_number_integer() && !version.is_number_unsigned()) ||
        version.get<std::int64_t>() != static_cast<std::int64_t>(serialization_version)) {
      throw SceneError("unsupported scene serialization version");
    }
    if (!root.at("name").is_string()) {
      throw SceneError("scene name must be a string");
    }
    const auto& entity_array = root.at("entities");
    require_array(entity_array, "scene.entities");

    Scene scene(root.at("name").get<std::string>());
    std::unordered_set<EntityId> seen;
    struct PendingParent {
      Entity child;
      Entity parent;
    };
    std::vector<PendingParent> pending_parents;
    for (const auto& item : entity_array) {
      require_object(item, "scene entity");
      reject_unknown_fields(item,
                            {"id", "name", "transform", "parent", "audio_source", "audio_listener",
                             "mesh", "material", "camera"},
                            "entity");
      const auto requested = parse_entity_id(item.at("id"));
      if (!seen.insert(entt::to_integral(requested)).second) {
        throw SceneError("duplicate entity identifier in scene JSON");
      }
      const auto entity = scene.create_entity_with_id(requested);

      if (item.contains("name")) {
        if (!item.at("name").is_string()) {
          throw SceneError("entity name must be a string");
        }
        scene.add_component<Name>(entity, Name{item.at("name").get<std::string>()});
      }
      if (item.contains("transform")) {
        const auto& transform_json = item.at("transform");
        require_object(transform_json, "entity transform");
        reject_unknown_fields(transform_json, {"position", "rotation", "scale"}, "transform");
        Transform transform;
        transform.position = parse_vec3(transform_json.at("position"), "transform.position");
        transform.rotation = parse_quaternion(transform_json.at("rotation"));
        transform.scale = parse_vec3(transform_json.at("scale"), "transform.scale");
        scene.add_component<Transform>(entity, std::move(transform));
      }
      if (item.contains("audio_source")) {
        scene.add_component<AudioSource>(entity, parse_audio_source(item.at("audio_source")));
      }
      if (item.contains("audio_listener")) {
        scene.add_component<AudioListener>(entity, parse_audio_listener(item.at("audio_listener")));
      }
      if (item.contains("mesh")) {
        scene.add_component<MeshComponent>(entity, parse_mesh(item.at("mesh")));
      }
      if (item.contains("material")) {
        scene.add_component<MaterialComponent>(entity, parse_material(item.at("material")));
      }
      if (item.contains("camera")) {
        scene.add_component<CameraComponent>(entity, parse_camera(item.at("camera")));
      }
      if (item.contains("parent")) {
        pending_parents.push_back({entity, parse_entity_id(item.at("parent"))});
      }
    }
    // Parent references are applied after every entity exists, so forward
    // references and arbitrary JSON entity ordering are supported.
    for (const auto& pending : pending_parents) {
      scene.set_parent(pending.child, pending.parent);
    }
    return scene;
  } catch (const SceneError&) {
    throw;
  } catch (const std::exception& error) {
    throw SceneError("invalid scene JSON: " + std::string(error.what()));
  }
}

void Scene::save(const std::filesystem::path& path) const {
  const std::string serialized = to_json().dump(2) + '\n';
  const auto parent = path.parent_path();
  if (!parent.empty()) {
    std::error_code error;
    std::filesystem::create_directories(parent, error);
    if (error) {
      throw SceneError("cannot create scene directory '" + parent.string() + "': " + error.message());
    }
  }

  auto temporary_path = path;
  temporary_path += ".tmp";
  TemporaryFile temporary(temporary_path);
  {
    std::ofstream output(temporary.path(), std::ios::trunc);
    if (!output) {
      throw SceneError("cannot open temporary scene for writing: " + temporary.path().string());
    }
    output << serialized;
    output.flush();
    if (!output) {
      throw SceneError("cannot write temporary scene: " + temporary.path().string());
    }
  }

  std::error_code error;
  std::filesystem::rename(temporary.path(), path, error);
  if (error) {
    throw SceneError("cannot replace scene '" + path.string() + "': " + error.message());
  }
  temporary.release();
}

Scene Scene::load(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw SceneError("cannot open scene for reading: " + path.string());
  }
  try {
    return from_json(Json::parse(input));
  } catch (const SceneError& error) {
    throw SceneError("cannot load scene '" + path.string() + "': " + error.what());
  } catch (const std::exception& error) {
    throw SceneError("cannot parse scene '" + path.string() + "': " + error.what());
  }
}

}  // namespace sakura::scene
