#include "sakura/physics_scene/scene_physics.hpp"

#include <cmath>
#include <string>
#include <utility>

#include "sakura/scene/prefab.hpp"
#include "test_framework.hpp"

namespace {

using sakura::physics::BodyId;
using sakura::physics::PhysicsError;
using sakura::physics::ScenePhysicsSync;
using sakura::physics::World;
using sakura::scene::Entity;
using sakura::scene::PhysicsConstraintComponent;
using sakura::scene::RigidBodyComponent;
using sakura::scene::Scene;
using sakura::scene::SceneError;
using sakura::scene::Transform;

sakura::physics::EntityId entity_id(Entity entity) {
  return static_cast<sakura::physics::EntityId>(entt::to_integral(entity));
}

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near_vec(const glm::vec3& actual, const glm::vec3& expected, float tolerance = 0.0002F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

template <typename Function>
bool physics_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const PhysicsError&) {
    return true;
  }
  return false;
}

template <typename Function>
bool scene_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const SceneError&) {
    return true;
  }
  return false;
}

Entity add_body(Scene& scene, const char* name, const glm::vec3& position) {
  const auto entity = scene.create_entity(name);
  Transform transform;
  transform.position = position;
  transform.scale = {2.0F, 3.0F, 4.0F};
  scene.add_component<Transform>(entity, transform);
  RigidBodyComponent body;
  body.shape.type = sakura::scene::PhysicsShapeType::Sphere;
  body.shape.radius = 0.5F;
  body.collision_mask = 0;
  scene.add_component<RigidBodyComponent>(entity, body);
  return entity;
}

void body_pose_velocity_and_write_back() {
  Scene scene("Body sync");
  const auto entity = add_body(scene, "Body", {0.0F, 4.0F, 0.0F});
  auto& body = scene.get_component<RigidBodyComponent>(entity);
  body.linear_velocity = {1.0F, 0.0F, 0.0F};
  body.angular_velocity = {0.0F, 1.0F, 0.0F};

  World world({0.0F, -9.81F, 0.0F});
  ScenePhysicsSync sync(world);
  sync.update(scene);
  SAKURA_CHECK(sync.body_count() == 1U);
  SAKURA_CHECK(sync.constraint_count() == 0U);
  const auto id = entity_id(entity);
  const BodyId body_id = world.body_for_entity(id);
  SAKURA_CHECK(body_id != sakura::physics::invalid_body);
  SAKURA_CHECK(near_vec(world.linear_velocity(body_id), body.linear_velocity));
  SAKURA_CHECK(near_vec(world.angular_velocity(body_id), body.angular_velocity));
  SAKURA_CHECK(near_vec(world.transform(body_id).position, {0.0F, 4.0F, 0.0F}));

  world.step_fixed(2);
  sync.write_back(scene);
  const auto& transform = scene.get_component<Transform>(entity);
  SAKURA_CHECK(transform.position.y < 4.0F);
  SAKURA_CHECK(near(transform.scale.x, 2.0F));
  SAKURA_CHECK(near(transform.scale.y, 3.0F));
  SAKURA_CHECK(near(transform.scale.z, 4.0F));
  SAKURA_CHECK(near_vec(scene.get_component<RigidBodyComponent>(entity).linear_velocity,
                        world.linear_velocity(body_id)));

  auto& scene_transform = scene.get_component<Transform>(entity);
  scene_transform.position = {2.0F, 5.0F, 1.0F};
  body.linear_velocity = {0.0F, 2.0F, 0.0F};
  body.angular_velocity = {1.0F, 0.0F, 0.0F};
  sync.update(scene);
  SAKURA_CHECK(world.body_for_entity(id) == body_id);
  SAKURA_CHECK(near_vec(world.transform(body_id).position, {2.0F, 5.0F, 1.0F}));
  SAKURA_CHECK(near_vec(world.linear_velocity(body_id), {0.0F, 2.0F, 0.0F}));
  SAKURA_CHECK(near_vec(world.angular_velocity(body_id), {1.0F, 0.0F, 0.0F}));

  SAKURA_CHECK(scene.remove_component<RigidBodyComponent>(entity));
  sync.update(scene);
  SAKURA_CHECK(sync.body_count() == 0U);
  SAKURA_CHECK(world.body_count() == 0U);
}

void constraint_binding_and_replacement() {
  Scene scene("Constraint sync");
  const auto first = add_body(scene, "First", {0.0F, 0.0F, 0.0F});
  const auto second = add_body(scene, "Second", {2.0F, 0.0F, 0.0F});
  const auto constraint_entity = scene.create_entity("Point constraint");
  PhysicsConstraintComponent constraint;
  constraint.type = PhysicsConstraintComponent::Type::Point;
  constraint.body1 = first;
  constraint.body2 = second;
  constraint.shared_point = false;
  constraint.point1 = {0.0F, 0.0F, 0.0F};
  constraint.point2 = {2.0F, 0.0F, 0.0F};
  scene.add_component<PhysicsConstraintComponent>(constraint_entity, constraint);

  World world(glm::vec3(0.0F));
  ScenePhysicsSync sync(world);
  sync.update(scene);
  SAKURA_CHECK(sync.body_count() == 2U);
  SAKURA_CHECK(sync.constraint_count() == 1U);
  SAKURA_CHECK(world.constraint_count() == 1U);
  auto state = world.snapshot();
  SAKURA_CHECK(state.constraints.size() == 1U);
  SAKURA_CHECK(state.constraints[0].kind == sakura::physics::ConstraintKind::Point);
  SAKURA_CHECK(state.constraints[0].body1 == entity_id(first));
  SAKURA_CHECK(state.constraints[0].body2 == entity_id(second));
  SAKURA_CHECK(!state.constraints[0].shared_point);

  scene.get_component<PhysicsConstraintComponent>(constraint_entity).enabled = false;
  sync.update(scene);
  state = world.snapshot();
  SAKURA_CHECK(!state.constraints[0].enabled);

  // A shape change replaces the runtime body and its attached constraint, but
  // the portable Scene entity references remain stable.
  scene.get_component<RigidBodyComponent>(first).shape.radius = 0.75F;
  sync.update(scene);
  SAKURA_CHECK(sync.body_count() == 2U);
  SAKURA_CHECK(sync.constraint_count() == 1U);
  state = world.snapshot();
  SAKURA_CHECK(state.constraints.size() == 1U);
  SAKURA_CHECK(state.constraints[0].body1 == entity_id(first));
  SAKURA_CHECK(state.constraints[0].body2 == entity_id(second));
}

void write_back_validates_before_writing() {
  Scene scene("Write-back validation");
  const auto first = add_body(scene, "First", glm::vec3(0.0F));
  const auto second = add_body(scene, "Second", glm::vec3(2.0F, 0.0F, 0.0F));
  World world(glm::vec3(0.0F));
  ScenePhysicsSync sync(world);
  sync.update(scene);
  const auto first_body = world.body_for_entity(entity_id(first));
  const auto second_body = world.body_for_entity(entity_id(second));
  world.set_transform(first_body, sakura::physics::Transform{{5.0F, 0.0F, 0.0F}});
  SAKURA_CHECK(world.remove_body(second_body));
  SAKURA_CHECK(physics_error_from([&] { sync.write_back(scene); }));
  SAKURA_CHECK(near_vec(scene.get_component<Transform>(first).position, glm::vec3(0.0F)));
}

void fixed_constraint_and_kinematic_validation() {
  {
    Scene scene("Fixed bridge");
    const auto first = add_body(scene, "First", glm::vec3(0.0F));
    const auto second = add_body(scene, "Second", glm::vec3(2.0F, 0.0F, 0.0F));
    const auto constraint_entity = scene.create_entity("Fixed constraint");
    PhysicsConstraintComponent constraint;
    constraint.type = PhysicsConstraintComponent::Type::Fixed;
    constraint.body1 = first;
    constraint.body2 = second;
    scene.add_component<PhysicsConstraintComponent>(constraint_entity, constraint);

    World world(glm::vec3(0.0F));
    ScenePhysicsSync sync(world);
    sync.update(scene);
    SAKURA_CHECK(world.snapshot().constraints[0].kind ==
                 sakura::physics::ConstraintKind::Fixed);
    scene.get_component<Transform>(first).position.x = 1.0F;
    sync.update(scene);
    SAKURA_CHECK(sync.constraint_count() == 1U);
    world.step_fixed(1);
    sync.write_back(scene);
    // Write-back records the simulated pose; the next reconciliation must not
    // mistake that ordinary simulation update for a new Scene pose edit.
    sync.update(scene);
    SAKURA_CHECK(sync.body_count() == 2U);
    SAKURA_CHECK(sync.constraint_count() == 1U);
  }

  Scene scene("Kinematic-only constraint");
  const auto first = add_body(scene, "First", glm::vec3(0.0F));
  const auto second = add_body(scene, "Second", glm::vec3(2.0F, 0.0F, 0.0F));
  scene.get_component<RigidBodyComponent>(first).type =
      sakura::scene::PhysicsBodyType::Kinematic;
  scene.get_component<RigidBodyComponent>(second).type =
      sakura::scene::PhysicsBodyType::Kinematic;
  const auto constraint_entity = scene.create_entity("Invalid constraint");
  PhysicsConstraintComponent constraint;
  constraint.type = PhysicsConstraintComponent::Type::Fixed;
  constraint.body1 = first;
  constraint.body2 = second;
  scene.add_component<PhysicsConstraintComponent>(constraint_entity, constraint);
  World world(glm::vec3(0.0F));
  ScenePhysicsSync sync(world);
  SAKURA_CHECK(physics_error_from([&] { sync.update(scene); }));
  SAKURA_CHECK(world.body_count() == 0U);
  SAKURA_CHECK(sync.body_count() == 0U);
  SAKURA_CHECK(sync.constraint_count() == 0U);
}

void clear_preserves_external_world_objects() {
  Scene scene("Ownership");
  (void)add_body(scene, "Owned", glm::vec3(0.0F));
  World world(glm::vec3(0.0F));
  sakura::physics::BodyDescription external;
  external.entity = 123456U;
  external.shape = sakura::physics::Shape::sphere(0.5F);
  external.collision_mask = 0;
  const auto external_body = world.add_body(external);
  {
    ScenePhysicsSync sync(world);
    sync.update(scene);
    SAKURA_CHECK(world.body_count() == 2U);
    sync.clear();
    SAKURA_CHECK(sync.body_count() == 0U);
    SAKURA_CHECK(world.body_count() == 1U);
    SAKURA_CHECK(world.contains(external_body));
  }
  SAKURA_CHECK(world.contains(external_body));
}

void invalid_batch_does_not_create_bindings() {
  Scene scene("Invalid constraint");
  const auto body = add_body(scene, "Body", glm::vec3(0.0F));
  const auto constraint_entity = scene.create_entity("Broken constraint");
  PhysicsConstraintComponent constraint;
  constraint.type = PhysicsConstraintComponent::Type::Fixed;
  constraint.body1 = body;
  constraint.body2 = sakura::scene::null_entity;
  scene.add_component<PhysicsConstraintComponent>(constraint_entity, constraint);

  World world(glm::vec3(0.0F));
  ScenePhysicsSync sync(world);
  SAKURA_CHECK(physics_error_from([&] { sync.update(scene); }));
  SAKURA_CHECK(world.body_count() == 0U);
  SAKURA_CHECK(sync.body_count() == 0U);
  SAKURA_CHECK(sync.constraint_count() == 0U);
}

void physics_json_and_prefab_references() {
  Scene source("Physics JSON");
  const auto first = add_body(source, "First", glm::vec3(0.0F));
  const auto second = add_body(source, "Second", glm::vec3(2.0F, 0.0F, 0.0F));
  source.set_parent(second, first);
  const auto constraint_entity = source.create_entity("Constraint");
  source.set_parent(constraint_entity, first);
  PhysicsConstraintComponent constraint;
  constraint.type = PhysicsConstraintComponent::Type::Point;
  constraint.body1 = first;
  constraint.body2 = second;
  constraint.point1 = {0.0F, 1.0F, 0.0F};
  constraint.point2 = {2.0F, 1.0F, 0.0F};
  source.add_component<PhysicsConstraintComponent>(constraint_entity, constraint);

  const auto json = source.to_json();
  SAKURA_CHECK(json.at("version") == 1);
  Scene loaded = Scene::from_json(json);
  const auto loaded_first = static_cast<Entity>(entt::to_integral(first));
  const auto loaded_second = static_cast<Entity>(entt::to_integral(second));
  const auto loaded_constraint = static_cast<Entity>(entt::to_integral(constraint_entity));
  SAKURA_CHECK(loaded.has_component<RigidBodyComponent>(loaded_first));
  SAKURA_CHECK(loaded.get_component<PhysicsConstraintComponent>(loaded_constraint).body2 ==
               loaded_second);

  auto malformed = json;
  bool found_constraint = false;
  for (auto& item : malformed["entities"]) {
    if (item.contains("physics_constraint")) {
      item["physics_constraint"]["body2"] = 999999U;
      found_constraint = true;
      break;
    }
  }
  SAKURA_CHECK(found_constraint);
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(malformed); }));

  auto unknown_field = json;
  bool found_body = false;
  for (auto& item : unknown_field["entities"]) {
    if (item.contains("rigid_body")) {
      item["rigid_body"]["unexpected"] = true;
      found_body = true;
      break;
    }
  }
  SAKURA_CHECK(found_body);
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(unknown_field); }));

  auto missing_transform = json;
  found_body = false;
  for (auto& item : missing_transform["entities"]) {
    if (item.contains("rigid_body")) {
      item.erase("transform");
      found_body = true;
      break;
    }
  }
  SAKURA_CHECK(found_body);
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(missing_transform); }));

  sakura::scene::PrefabLibrary library;
  library.add("pair", sakura::scene::Prefab(std::move(source), first));
  Scene target("Prefab target");
  (void)target.create_entity("Existing target entity");
  (void)library.instantiate(target, "pair");
  Entity copied_constraint = sakura::scene::null_entity;
  for (const auto entity : target.entities()) {
    if (target.has_component<PhysicsConstraintComponent>(entity)) {
      copied_constraint = entity;
    }
  }
  SAKURA_CHECK(copied_constraint != sakura::scene::null_entity);
  const auto& copied = target.get_component<PhysicsConstraintComponent>(copied_constraint);
  SAKURA_CHECK(target.valid(copied.body1));
  SAKURA_CHECK(target.valid(copied.body2));
  SAKURA_CHECK(target.has_component<RigidBodyComponent>(copied.body1));
  SAKURA_CHECK(target.has_component<RigidBodyComponent>(copied.body2));
  SAKURA_CHECK(copied.body1 != first);
  SAKURA_CHECK(copied.body2 != second);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("Scene physics body pose and velocity synchronization",
                            body_pose_velocity_and_write_back, failures);
  sakura::testing::run_test("Scene physics constraint binding and replacement",
                            constraint_binding_and_replacement, failures);
  sakura::testing::run_test("Scene physics write-back validates before writing",
                            write_back_validates_before_writing, failures);
  sakura::testing::run_test("Scene physics fixed constraints and kinematic validation",
                            fixed_constraint_and_kinematic_validation, failures);
  sakura::testing::run_test("Scene physics cleanup preserves external World bodies",
                            clear_preserves_external_world_objects, failures);
  sakura::testing::run_test("Scene physics rejects invalid batches before binding",
                            invalid_batch_does_not_create_bindings, failures);
  sakura::testing::run_test("Scene physics JSON and prefab references",
                            physics_json_and_prefab_references, failures);
  return failures == 0 ? 0 : 1;
}
