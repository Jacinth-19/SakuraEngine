#include <iostream>

#include "sakura/scene/scene.hpp"

int main() {
  sakura::scene::Scene scene("Scene example");
  const auto root = scene.create_entity("Root");
  const auto child = scene.create_entity("Child");

  sakura::scene::Transform transform;
  transform.position = {0.0F, 1.0F, 2.0F};
  scene.add_component<sakura::scene::Transform>(child, transform);

  std::cout << "Root entity ID: " << entt::to_integral(root) << '\n';
  std::cout << scene.to_json().dump(2) << '\n';
  return 0;
}
