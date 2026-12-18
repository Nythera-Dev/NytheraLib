#include "render/animation/animation_manager.h"
#include "render/scene/node.h"
#include "wayland/surface.h"
#include "wayland/wayland_connection.h"

#include <cassert>

class TestSurface final : public Surface {
public:
  using Surface::Surface;
  bool initialize() override { return true; }
};

int main() {
  WaylandConnection connection;
  AnimationManager a, b, local;
  TestSurface surface(connection);
  Node root;
  auto* child = root.addChild(std::make_unique<Node>());
  auto* independent = root.addChild(std::make_unique<Node>());
  independent->setAnimationManager(&local);
  surface.setSceneRoot(&root);
  surface.setAnimationManager(&a);
  assert(child->animationManager() == &a);
  auto* late = child->addChild(std::make_unique<Node>());
  assert(late->animationManager() == &a);
  a.animate(0, 1, 200, Easing::Linear, [](float) {}, {}, late);
  assert(a.hasActive());
  auto recycled = root.removeChild(child);
  assert(!a.hasActive() && !late->animationManager());
  surface.setAnimationManager(&b);
  root.insertChildAt(0, std::move(recycled));
  assert(late->animationManager() == &b && independent->animationManager() == &local);
  surface.setSceneRoot(nullptr);
  assert(!root.animationManager() && !late->animationManager());
  assert(independent->animationManager() == &local);
  {
    Node temporary;
    surface.setSceneRoot(&temporary);
    assert(temporary.animationManager() == &b);
  }
  surface.setSceneRoot(&root);
  assert(root.animationManager() == &b);
}
