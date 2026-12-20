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

std::uint32_t parse_u32(const Json& value, const char* field) {
  const Entity parsed = parse_entity_id(value);
  const std::uint64_t raw = static_cast<std::uint64_t>(entt::to_integral(parsed));
  if (raw > std::numeric_limits<std::uint32_t>::max()) {
    throw SceneError(std::string(field) + " exceeds the 32-bit range");
  }
  return static_cast<std::uint32_t>(raw);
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

void validate_toon(const ToonSettings& toon) {
  if (toon.ramp != ToonRamp::TwoStep && toon.ramp != ToonRamp::ThreeStep &&
      toon.ramp != ToonRamp::FourStep) {
    throw SceneError("toon ramp mode is invalid");
  }
  const auto invalid_color = [](const glm::vec3& value) {
    return !finite_vec3(value) || value.x < 0.0F || value.y < 0.0F || value.z < 0.0F;
  };
  if (invalid_color(toon.shadow_color) || invalid_color(toon.highlight_color) ||
      invalid_color(toon.specular_color) || invalid_color(toon.rim_color) ||
      !std::isfinite(toon.specular_strength) || !std::isfinite(toon.rim_strength) ||
      !std::isfinite(toon.rim_power) || toon.specular_strength < 0.0F ||
      toon.rim_strength < 0.0F || toon.rim_power <= 0.0F) {
    throw SceneError("toon colors, strengths, or rim power are invalid");
  }
}

void validate_material(const MaterialComponent& material) {
  validate_toon(material.toon);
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

void validate_advanced_material(const AdvancedMaterialComponent& advanced) {
  if (advanced.model != AdvancedSurfaceModel::Standard &&
      advanced.model != AdvancedSurfaceModel::Skin &&
      advanced.model != AdvancedSurfaceModel::Hair &&
      advanced.model != AdvancedSurfaceModel::Fabric) {
    throw SceneError("advanced surface model is invalid");
  }
  const auto invalid_color = [](const glm::vec3& value) {
    return !finite_vec3(value) || value.x < 0.0F || value.y < 0.0F || value.z < 0.0F;
  };
  if (!finite_vec3(advanced.tangent) || invalid_color(advanced.subsurface_color) ||
      invalid_color(advanced.subsurface_radius) || invalid_color(advanced.sheen_color) ||
      !std::isfinite(advanced.subsurface_strength) || !std::isfinite(advanced.anisotropy) ||
      !std::isfinite(advanced.sheen_strength) || !std::isfinite(advanced.sheen_roughness) ||
      !std::isfinite(advanced.hair_specular_strength) ||
      !std::isfinite(advanced.hair_specular_power) || advanced.subsurface_strength < 0.0F ||
      advanced.subsurface_strength > 1.0F || advanced.anisotropy < -1.0F ||
      advanced.anisotropy > 1.0F || advanced.sheen_strength < 0.0F ||
      advanced.sheen_strength > 1.0F || advanced.sheen_roughness <= 0.0F ||
      advanced.hair_specular_strength < 0.0F || advanced.hair_specular_power <= 0.0F ||
      advanced.subsurface_radius.x <= 0.0F || advanced.subsurface_radius.y <= 0.0F ||
      advanced.subsurface_radius.z <= 0.0F ||
      ((advanced.model == AdvancedSurfaceModel::Hair ||
        advanced.model == AdvancedSurfaceModel::Fabric) &&
       glm::length(advanced.tangent) <= 1.0e-6F)) {
    throw SceneError("advanced material values or tangent are invalid");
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

const char* toon_ramp_to_string(ToonRamp ramp) {
  switch (ramp) {
    case ToonRamp::TwoStep:
      return "two_step";
    case ToonRamp::ThreeStep:
      return "three_step";
    case ToonRamp::FourStep:
      return "four_step";
  }
  throw SceneError("unknown toon ramp mode");
}

ToonRamp parse_toon_ramp(const Json& value) {
  if (!value.is_string()) {
    throw SceneError("material.toon.ramp must be a string");
  }
  const std::string ramp = value.get<std::string>();
  if (ramp == "two_step") {
    return ToonRamp::TwoStep;
  }
  if (ramp == "three_step") {
    return ToonRamp::ThreeStep;
  }
  if (ramp == "four_step") {
    return ToonRamp::FourStep;
  }
  throw SceneError("unknown toon ramp mode '" + ramp + "'");
}

ToonSettings parse_toon(const Json& value) {
  require_object(value, "material.toon");
  reject_unknown_fields(value,
                        {"enabled", "ramp", "shadow_color", "highlight_color",
                         "specular_strength", "specular_color", "rim_strength", "rim_color",
                         "rim_power"},
                        "material.toon");
  ToonSettings toon;
  toon.enabled = parse_bool(value.at("enabled"), "material.toon.enabled");
  toon.ramp = parse_toon_ramp(value.at("ramp"));
  toon.shadow_color = parse_vec3(value.at("shadow_color"), "material.toon.shadow_color");
  toon.highlight_color =
      parse_vec3(value.at("highlight_color"), "material.toon.highlight_color");
  toon.specular_strength =
      parse_float(value.at("specular_strength"), "material.toon.specular_strength");
  toon.specular_color = parse_vec3(value.at("specular_color"), "material.toon.specular_color");
  toon.rim_strength = parse_float(value.at("rim_strength"), "material.toon.rim_strength");
  toon.rim_color = parse_vec3(value.at("rim_color"), "material.toon.rim_color");
  toon.rim_power = parse_float(value.at("rim_power"), "material.toon.rim_power");
  validate_toon(toon);
  return toon;
}

Json toon_to_json(const ToonSettings& toon) {
  validate_toon(toon);
  return {{"enabled", toon.enabled},
          {"ramp", toon_ramp_to_string(toon.ramp)},
          {"shadow_color", vec3_to_json(toon.shadow_color)},
          {"highlight_color", vec3_to_json(toon.highlight_color)},
          {"specular_strength", toon.specular_strength},
          {"specular_color", vec3_to_json(toon.specular_color)},
          {"rim_strength", toon.rim_strength},
          {"rim_color", vec3_to_json(toon.rim_color)},
          {"rim_power", toon.rim_power}};
}

MaterialComponent parse_material(const Json& value) {
  require_object(value, "entity material");
  reject_unknown_fields(value,
                        {"base_color", "emissive", "roughness", "metallic", "double_sided",
                         "unlit", "toon"},
                        "material");
  MaterialComponent material;
  material.base_color = parse_vec4(value.at("base_color"), "material.base_color");
  material.emissive = parse_vec3(value.at("emissive"), "material.emissive");
  material.roughness = parse_float(value.at("roughness"), "material.roughness");
  material.metallic = parse_float(value.at("metallic"), "material.metallic");
  material.double_sided = parse_bool(value.at("double_sided"), "material.double_sided");
  material.unlit = parse_bool(value.at("unlit"), "material.unlit");
  if (value.contains("toon")) {
    material.toon = parse_toon(value.at("toon"));
  }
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
          {"unlit", material.unlit},
          {"toon", toon_to_json(material.toon)}};
}

const char* advanced_model_to_string(AdvancedSurfaceModel model) {
  switch (model) {
    case AdvancedSurfaceModel::Standard:
      return "standard";
    case AdvancedSurfaceModel::Skin:
      return "skin";
    case AdvancedSurfaceModel::Hair:
      return "hair";
    case AdvancedSurfaceModel::Fabric:
      return "fabric";
  }
  throw SceneError("unknown advanced surface model");
}

AdvancedSurfaceModel parse_advanced_model(const Json& value) {
  if (!value.is_string()) {
    throw SceneError("advanced_material.model must be a string");
  }
  const std::string model = value.get<std::string>();
  if (model == "standard") {
    return AdvancedSurfaceModel::Standard;
  }
  if (model == "skin") {
    return AdvancedSurfaceModel::Skin;
  }
  if (model == "hair") {
    return AdvancedSurfaceModel::Hair;
  }
  if (model == "fabric") {
    return AdvancedSurfaceModel::Fabric;
  }
  throw SceneError("unknown advanced surface model '" + model + "'");
}

AdvancedMaterialComponent parse_advanced_material(const Json& value) {
  require_object(value, "entity advanced_material");
  reject_unknown_fields(value,
                        {"model", "tangent", "subsurface_strength", "subsurface_color",
                         "subsurface_radius", "anisotropy", "sheen_strength", "sheen_color",
                         "sheen_roughness", "hair_specular_strength", "hair_specular_power"},
                        "advanced_material");
  AdvancedMaterialComponent advanced;
  advanced.model = parse_advanced_model(value.at("model"));
  advanced.tangent = parse_vec3(value.at("tangent"), "advanced_material.tangent");
  advanced.subsurface_strength =
      parse_float(value.at("subsurface_strength"), "advanced_material.subsurface_strength");
  advanced.subsurface_color =
      parse_vec3(value.at("subsurface_color"), "advanced_material.subsurface_color");
  advanced.subsurface_radius =
      parse_vec3(value.at("subsurface_radius"), "advanced_material.subsurface_radius");
  advanced.anisotropy = parse_float(value.at("anisotropy"), "advanced_material.anisotropy");
  advanced.sheen_strength =
      parse_float(value.at("sheen_strength"), "advanced_material.sheen_strength");
  advanced.sheen_color = parse_vec3(value.at("sheen_color"), "advanced_material.sheen_color");
  advanced.sheen_roughness =
      parse_float(value.at("sheen_roughness"), "advanced_material.sheen_roughness");
  advanced.hair_specular_strength = parse_float(
      value.at("hair_specular_strength"), "advanced_material.hair_specular_strength");
  advanced.hair_specular_power =
      parse_float(value.at("hair_specular_power"), "advanced_material.hair_specular_power");
  validate_advanced_material(advanced);
  return advanced;
}

Json advanced_material_to_json(const AdvancedMaterialComponent& advanced) {
  validate_advanced_material(advanced);
  return {{"model", advanced_model_to_string(advanced.model)},
          {"tangent", vec3_to_json(advanced.tangent)},
          {"subsurface_strength", advanced.subsurface_strength},
          {"subsurface_color", vec3_to_json(advanced.subsurface_color)},
          {"subsurface_radius", vec3_to_json(advanced.subsurface_radius)},
          {"anisotropy", advanced.anisotropy},
          {"sheen_strength", advanced.sheen_strength},
          {"sheen_color", vec3_to_json(advanced.sheen_color)},
          {"sheen_roughness", advanced.sheen_roughness},
          {"hair_specular_strength", advanced.hair_specular_strength},
          {"hair_specular_power", advanced.hair_specular_power}};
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

void validate_light(const LightComponent& light) {
  if (light.type != LightType::Directional && light.type != LightType::Point) {
    throw SceneError("unknown light type");
  }
  if (!finite_vec3(light.direction) || !finite_vec3(light.position) ||
      !finite_vec3(light.color) || !std::isfinite(light.intensity) ||
      !std::isfinite(light.range) || light.color.x < 0.0F || light.color.y < 0.0F ||
      light.color.z < 0.0F || light.intensity < 0.0F || light.range <= 0.0F ||
      (light.type == LightType::Directional && glm::length(light.direction) <= 1.0e-6F)) {
    throw SceneError("light values or type are invalid");
  }
}

const char* light_type_to_string(LightType type) {
  switch (type) {
    case LightType::Directional:
      return "directional";
    case LightType::Point:
      return "point";
  }
  throw SceneError("unknown light type");
}

LightType parse_light_type(const Json& value) {
  if (!value.is_string()) {
    throw SceneError("light.type must be a string");
  }
  const std::string type = value.get<std::string>();
  if (type == "directional") {
    return LightType::Directional;
  }
  if (type == "point") {
    return LightType::Point;
  }
  throw SceneError("unknown light type '" + type + "'");
}

LightComponent parse_light(const Json& value) {
  require_object(value, "entity light");
  reject_unknown_fields(value,
                        {"type", "direction", "position", "color", "intensity", "range", "active"},
                        "light");
  LightComponent light;
  light.type = parse_light_type(value.at("type"));
  light.direction = parse_vec3(value.at("direction"), "light.direction");
  light.position = parse_vec3(value.at("position"), "light.position");
  light.color = parse_vec3(value.at("color"), "light.color");
  light.intensity = parse_float(value.at("intensity"), "light.intensity");
  light.range = parse_float(value.at("range"), "light.range");
  light.active = parse_bool(value.at("active"), "light.active");
  validate_light(light);
  return light;
}

Json light_to_json(const LightComponent& light) {
  validate_light(light);
  return {{"type", light_type_to_string(light.type)},
          {"direction", vec3_to_json(light.direction)},
          {"position", vec3_to_json(light.position)},
          {"color", vec3_to_json(light.color)},
          {"intensity", light.intensity},
          {"range", light.range},
          {"active", light.active}};
}

void validate_physics_shape(const PhysicsShape& shape) {
  if (!finite_vec3(shape.half_extents) || !std::isfinite(shape.radius) ||
      !std::isfinite(shape.half_height)) {
    throw SceneError("physics shape values must be finite");
  }
  if (shape.type != PhysicsShapeType::Box && shape.type != PhysicsShapeType::Sphere &&
      shape.type != PhysicsShapeType::Capsule) {
    throw SceneError("unknown physics shape type");
  }
  switch (shape.type) {
    case PhysicsShapeType::Box:
      if (shape.half_extents.x <= 0.0F || shape.half_extents.y <= 0.0F ||
          shape.half_extents.z <= 0.0F) {
        throw SceneError("physics box half extents must be positive");
      }
      break;
    case PhysicsShapeType::Sphere:
      if (shape.radius <= 0.0F) {
        throw SceneError("physics sphere radius must be positive");
      }
      break;
    case PhysicsShapeType::Capsule:
      if (shape.radius <= 0.0F || shape.half_height < 0.0F) {
        throw SceneError("physics capsule dimensions are invalid");
      }
      break;
  }
}

const char* physics_body_type_to_string(PhysicsBodyType type) {
  switch (type) {
    case PhysicsBodyType::Static:
      return "static";
    case PhysicsBodyType::Dynamic:
      return "dynamic";
    case PhysicsBodyType::Kinematic:
      return "kinematic";
  }
  throw SceneError("unknown physics body type");
}

PhysicsBodyType parse_physics_body_type(const Json& value) {
  if (!value.is_string()) {
    throw SceneError("rigid_body.type must be a string");
  }
  const std::string type = value.get<std::string>();
  if (type == "static") {
    return PhysicsBodyType::Static;
  }
  if (type == "dynamic") {
    return PhysicsBodyType::Dynamic;
  }
  if (type == "kinematic") {
    return PhysicsBodyType::Kinematic;
  }
  throw SceneError("unknown rigid body type '" + type + "'");
}

const char* physics_shape_type_to_string(PhysicsShapeType type) {
  switch (type) {
    case PhysicsShapeType::Box:
      return "box";
    case PhysicsShapeType::Sphere:
      return "sphere";
    case PhysicsShapeType::Capsule:
      return "capsule";
  }
  throw SceneError("unknown physics shape type");
}

PhysicsShape parse_physics_shape(const Json& value) {
  require_object(value, "rigid_body.shape");
  reject_unknown_fields(value, {"type", "half_extents", "radius", "half_height"},
                        "rigid_body.shape");
  if (!value.at("type").is_string()) {
    throw SceneError("rigid_body.shape.type must be a string");
  }
  const std::string type = value.at("type").get<std::string>();
  PhysicsShape result;
  if (type == "box") {
    result.type = PhysicsShapeType::Box;
  } else if (type == "sphere") {
    result.type = PhysicsShapeType::Sphere;
  } else if (type == "capsule") {
    result.type = PhysicsShapeType::Capsule;
  } else {
    throw SceneError("unknown physics shape type '" + type + "'");
  }
  result.half_extents = parse_vec3(value.at("half_extents"), "rigid_body.shape.half_extents");
  result.radius = parse_float(value.at("radius"), "rigid_body.shape.radius");
  result.half_height = parse_float(value.at("half_height"), "rigid_body.shape.half_height");
  validate_physics_shape(result);
  return result;
}

Json physics_shape_to_json(const PhysicsShape& shape) {
  validate_physics_shape(shape);
  return {{"type", physics_shape_type_to_string(shape.type)},
          {"half_extents", vec3_to_json(shape.half_extents)},
          {"radius", shape.radius},
          {"half_height", shape.half_height}};
}

void validate_rigid_body(const RigidBodyComponent& body) {
  validate_physics_shape(body.shape);
  if (body.type != PhysicsBodyType::Static && body.type != PhysicsBodyType::Dynamic &&
      body.type != PhysicsBodyType::Kinematic) {
    throw SceneError("unknown physics body type");
  }
  if (!finite_vec3(body.linear_velocity) || !finite_vec3(body.angular_velocity) ||
      !std::isfinite(body.mass) || !std::isfinite(body.friction) ||
      !std::isfinite(body.restitution) || body.friction < 0.0F || body.restitution < 0.0F ||
      (body.type != PhysicsBodyType::Static && body.mass <= 0.0F) ||
      (body.type == PhysicsBodyType::Static &&
       (glm::length(body.linear_velocity) > 1.0e-6F ||
        glm::length(body.angular_velocity) > 1.0e-6F))) {
    throw SceneError("rigid body settings or velocities are invalid");
  }
}

RigidBodyComponent parse_rigid_body(const Json& value) {
  require_object(value, "entity rigid_body");
  reject_unknown_fields(value,
                        {"shape", "type", "linear_velocity", "angular_velocity", "mass",
                         "friction", "restitution", "sensor", "collision_group",
                         "collision_mask"},
                        "rigid_body");
  RigidBodyComponent result;
  result.shape = parse_physics_shape(value.at("shape"));
  result.type = parse_physics_body_type(value.at("type"));
  result.linear_velocity =
      parse_vec3(value.at("linear_velocity"), "rigid_body.linear_velocity");
  result.angular_velocity =
      parse_vec3(value.at("angular_velocity"), "rigid_body.angular_velocity");
  result.mass = parse_float(value.at("mass"), "rigid_body.mass");
  result.friction = parse_float(value.at("friction"), "rigid_body.friction");
  result.restitution = parse_float(value.at("restitution"), "rigid_body.restitution");
  result.sensor = parse_bool(value.at("sensor"), "rigid_body.sensor");
  result.collision_group =
      parse_u32(value.at("collision_group"), "rigid_body.collision_group");
  result.collision_mask =
      parse_u32(value.at("collision_mask"), "rigid_body.collision_mask");
  validate_rigid_body(result);
  return result;
}

Json rigid_body_to_json(const RigidBodyComponent& body) {
  validate_rigid_body(body);
  return {{"shape", physics_shape_to_json(body.shape)},
          {"type", physics_body_type_to_string(body.type)},
          {"linear_velocity", vec3_to_json(body.linear_velocity)},
          {"angular_velocity", vec3_to_json(body.angular_velocity)},
          {"mass", body.mass},
          {"friction", body.friction},
          {"restitution", body.restitution},
          {"sensor", body.sensor},
          {"collision_group", body.collision_group},
          {"collision_mask", body.collision_mask}};
}

void validate_physics_constraint(const PhysicsConstraintComponent& constraint) {
  if (constraint.type != PhysicsConstraintComponent::Type::Fixed &&
      constraint.type != PhysicsConstraintComponent::Type::Point) {
    throw SceneError("unknown physics constraint type");
  }
  if (constraint.body1 == null_entity || constraint.body2 == null_entity ||
      constraint.body1 == constraint.body2 ||
      (constraint.type == PhysicsConstraintComponent::Type::Point &&
       (!finite_vec3(constraint.point1) || !finite_vec3(constraint.point2)))) {
    throw SceneError("physics constraint body references or points are invalid");
  }
}

PhysicsConstraintComponent parse_physics_constraint(const Json& value) {
  require_object(value, "entity physics_constraint");
  if (!value.at("type").is_string()) {
    throw SceneError("physics_constraint.type must be a string");
  }
  const std::string type = value.at("type").get<std::string>();
  PhysicsConstraintComponent result;
  if (type == "fixed") {
    result.type = PhysicsConstraintComponent::Type::Fixed;
    reject_unknown_fields(value, {"type", "body1", "body2", "enabled"},
                          "physics_constraint");
  } else if (type == "point") {
    result.type = PhysicsConstraintComponent::Type::Point;
    reject_unknown_fields(value,
                          {"type", "body1", "body2", "enabled", "shared_point", "point1",
                           "point2"},
                          "physics_constraint");
  } else {
    throw SceneError("unknown physics constraint type '" + type + "'");
  }
  result.body1 = parse_entity_id(value.at("body1"));
  result.body2 = parse_entity_id(value.at("body2"));
  result.enabled = parse_bool(value.at("enabled"), "physics_constraint.enabled");
  if (result.type == PhysicsConstraintComponent::Type::Point) {
    result.shared_point =
        parse_bool(value.at("shared_point"), "physics_constraint.shared_point");
    result.point1 = parse_vec3(value.at("point1"), "physics_constraint.point1");
    result.point2 = parse_vec3(value.at("point2"), "physics_constraint.point2");
  }
  validate_physics_constraint(result);
  return result;
}

Json physics_constraint_to_json(const PhysicsConstraintComponent& constraint) {
  validate_physics_constraint(constraint);
  Json result = {{"type", constraint.type == PhysicsConstraintComponent::Type::Fixed ? "fixed"
                                                                                   : "point"},
                 {"body1", static_cast<std::uint64_t>(entt::to_integral(constraint.body1))},
                 {"body2", static_cast<std::uint64_t>(entt::to_integral(constraint.body2))},
                 {"enabled", constraint.enabled}};
  if (constraint.type == PhysicsConstraintComponent::Type::Point) {
    result["shared_point"] = constraint.shared_point;
    result["point1"] = vec3_to_json(constraint.point1);
    result["point2"] = vec3_to_json(constraint.point2);
  }
  return result;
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
      if (const auto* advanced = registry_.try_get<AdvancedMaterialComponent>(entity);
          advanced != nullptr) {
        item["advanced_material"] = advanced_material_to_json(*advanced);
      }
      if (const auto* camera = registry_.try_get<CameraComponent>(entity); camera != nullptr) {
        item["camera"] = camera_to_json(*camera);
      }
      if (const auto* light = registry_.try_get<LightComponent>(entity); light != nullptr) {
        item["light"] = light_to_json(*light);
      }
      if (const auto* body = registry_.try_get<RigidBodyComponent>(entity); body != nullptr) {
        if (!registry_.valid(entity) || !has_component<Transform>(entity)) {
          throw SceneError("rigid body entities require a Transform component");
        }
        item["rigid_body"] = rigid_body_to_json(*body);
      }
      if (const auto* constraint = registry_.try_get<PhysicsConstraintComponent>(entity);
          constraint != nullptr) {
        validate_physics_constraint(*constraint);
        if (!valid(constraint->body1) || !valid(constraint->body2) ||
            !has_component<RigidBodyComponent>(constraint->body1) ||
            !has_component<RigidBodyComponent>(constraint->body2)) {
          throw SceneError("physics constraint references a missing rigid body");
        }
        const auto& first_body = get_component<RigidBodyComponent>(constraint->body1);
        const auto& second_body = get_component<RigidBodyComponent>(constraint->body2);
        if (first_body.type != PhysicsBodyType::Dynamic &&
            second_body.type != PhysicsBodyType::Dynamic) {
          throw SceneError("physics constraint requires at least one dynamic body");
        }
        item["physics_constraint"] = physics_constraint_to_json(*constraint);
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
                             "mesh", "material", "advanced_material", "camera", "light",
                             "rigid_body", "physics_constraint"},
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
      if (item.contains("advanced_material")) {
        scene.add_component<AdvancedMaterialComponent>(
            entity, parse_advanced_material(item.at("advanced_material")));
      }
      if (item.contains("camera")) {
        scene.add_component<CameraComponent>(entity, parse_camera(item.at("camera")));
      }
      if (item.contains("light")) {
        scene.add_component<LightComponent>(entity, parse_light(item.at("light")));
      }
      if (item.contains("rigid_body")) {
        scene.add_component<RigidBodyComponent>(entity, parse_rigid_body(item.at("rigid_body")));
      }
      if (item.contains("physics_constraint")) {
        scene.add_component<PhysicsConstraintComponent>(
            entity, parse_physics_constraint(item.at("physics_constraint")));
      }
      if (item.contains("parent")) {
        pending_parents.push_back({entity, parse_entity_id(item.at("parent"))});
      }
    }
    // Physics references are resolved only after the complete entity batch has
    // been created, just like parent references.
    for (const auto entity : scene.entities()) {
      if (scene.has_component<RigidBodyComponent>(entity) &&
          !scene.has_component<Transform>(entity)) {
        throw SceneError("rigid body entities require a Transform component");
      }
      if (scene.has_component<PhysicsConstraintComponent>(entity)) {
        const auto& constraint = scene.get_component<PhysicsConstraintComponent>(entity);
        validate_physics_constraint(constraint);
        if (!scene.valid(constraint.body1) || !scene.valid(constraint.body2) ||
            !scene.has_component<RigidBodyComponent>(constraint.body1) ||
            !scene.has_component<RigidBodyComponent>(constraint.body2)) {
          throw SceneError("physics constraint references a missing rigid body");
        }
        const auto& first_body = scene.get_component<RigidBodyComponent>(constraint.body1);
        const auto& second_body = scene.get_component<RigidBodyComponent>(constraint.body2);
        if (first_body.type != PhysicsBodyType::Dynamic &&
            second_body.type != PhysicsBodyType::Dynamic) {
          throw SceneError("physics constraint requires at least one dynamic body");
        }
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
