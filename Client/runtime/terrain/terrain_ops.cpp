#include "terrain_ops.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "hole_shape.hpp"
#include "kcd2s/integration/script_channel.hpp"
#include "merged_grass.hpp"
#include "terrain_edits.hpp"

namespace kcds::runtime::terrain::ops {
namespace {

namespace sdk = kcd2s::sdk;
namespace integration = kcd2s::integration;

// Orders kept between two frames at most. A brush stroke's dabs fit, and so does an opened World
// Architect work, which shows its grass circles again and hides them again (thousands) and undoes
// and replays its ground edits, all between two frames.
constexpr std::size_t kMaxQueued = 16384;
// The most points a hole's outline has.
constexpr std::size_t kMaxOutline = 64;

enum class Kind : std::uint8_t { Edit, Revert, HideGrass, ShowGrass };

struct Order {
  Kind kind = Kind::Edit;
  std::uint32_t id = 0;
  Edit edit;
};

std::mutex queue_mutex;
std::vector<Order> queued;

double number(const sdk::Value& value, const char* name, double fallback) {
  const sdk::Value* field = integration::script_field(value, name);
  if (!field) {
    return fallback;
  }
  if (field->tag() == sdk::Tag::Double) {
    return field->as_double();
  }
  if (field->tag() == sdk::Tag::Int) {
    return double(field->as_int());
  }
  return fallback;
}

std::string text(const sdk::Value& value, const char* name) {
  const sdk::Value* field = integration::script_field(value, name);
  return field && field->tag() == sdk::Tag::Str ? field->as_str() : std::string();
}

double number_of(const sdk::Value& value) {
  if (value.tag() == sdk::Tag::Double) {
    return value.as_double();
  }
  if (value.tag() == sdk::Tag::Int) {
    return double(value.as_int());
  }
  return 0.0;
}

// A hole's outline, "points": [[x, y], ...], at most kMaxOutline of them; empty when missing.
Outline outline_of(const sdk::Value& message) {
  Outline outline;
  const sdk::Value* list = integration::script_field(message, "points");
  if (!list || list->tag() != sdk::Tag::Array) {
    return outline;
  }
  for (const sdk::Value& point : list->as_array()) {
    if (outline.size() >= kMaxOutline) {
      break;
    }
    if (point.tag() != sdk::Tag::Array || point.as_array().size() < 2) {
      continue;
    }
    outline.push_back(
        {float(number_of(point.as_array()[0])), float(number_of(point.as_array()[1]))});
  }
  return outline;
}

}  // namespace

bool handle_runtime_message(const sdk::Value& message) {
  const std::string operation = integration::script_operation(message);
  if (operation == "architectGrass") {
    // World Architect's nature brush: the level's grass carpet hidden in a circle, or back.
    Order order;
    order.id = std::uint32_t(number(message, "id", 0));
    order.kind = text(message, "kind") == "show" ? Kind::ShowGrass : Kind::HideGrass;
    order.edit.x = float(number(message, "x", 0));
    order.edit.y = float(number(message, "y", 0));
    order.edit.radius = float(number(message, "radius", 0));
    std::lock_guard<std::mutex> lock(queue_mutex);
    if (queued.size() < kMaxQueued && order.id != 0) {
      queued.push_back(order);
    }
    return true;
  }
  if (operation != "localTerrain") {
    return false;
  }
  Order order;
  order.id = std::uint32_t(number(message, "id", 0));
  const std::string kind = text(message, "kind");
  if (kind == "revert") {
    order.kind = Kind::Revert;
  } else if (kind == "edit") {
    const std::string shape = text(message, "shape");
    if (shape == "flatten") {
      order.edit.shape = Shape::Flatten;
    } else if (shape == "raise") {
      order.edit.shape = Shape::Raise;
    } else if (shape == "paint") {
      order.edit.shape = Shape::Paint;
    } else if (shape == "hole") {
      order.edit.shape = Shape::Hole;
    } else {
      return true;
    }
    order.edit.x = float(number(message, "x", 0));
    order.edit.y = float(number(message, "y", 0));
    order.edit.radius = float(number(message, "radius", 1));
    order.edit.falloff = float(number(message, "falloff", 0));
    order.edit.value = float(number(message, "value", 0));
    order.edit.material = text(message, "material").substr(0, 64);
    if (order.edit.shape == Shape::Hole) {
      // An outline: the samples looked at are those of the circle around it.
      order.edit.polygon = outline_of(message);
      order.edit.falloff = 0.0f;
      if (order.edit.polygon.size() >= 3) {
        const Circle circle = circle_around(order.edit.polygon);
        order.edit.x = circle.x;
        order.edit.y = circle.y;
        order.edit.radius = circle.radius;
      } else {
        order.edit.polygon.clear();
      }
    }
  } else {
    return true;
  }
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (queued.size() < kMaxQueued) {
    queued.push_back(std::move(order));
  }
  return true;
}

void frame(bool in_world) {
  if (!in_world) {
    return;
  }
  std::vector<Order> orders;
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    orders.swap(queued);
  }
  // The ground edits and reverts of a frame are one batch (terrain_edits.hpp begin_batch): the
  // ground settles once for them, settled before a grass order so they still happen in order.
  bool batch_open = false;
  for (const Order& order : orders) {
    const bool ground = order.kind == Kind::Edit || order.kind == Kind::Revert;
    if (ground && !batch_open) {
      begin_batch();
      batch_open = true;
    } else if (!ground && batch_open) {
      end_batch();
      batch_open = false;
    }
    if (order.kind == Kind::Revert) {
      revert(order.id);
    } else if (order.kind == Kind::HideGrass) {
      grass::hide(order.id, order.edit.x, order.edit.y, order.edit.radius);
    } else if (order.kind == Kind::ShowGrass) {
      grass::show(order.id);
    } else {
      apply(order.id, order.edit);
    }
  }
  if (batch_open) {
    end_batch();
  }
  grass::frame();
}

void reset() {
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    queued.clear();
  }
  grass::reset();
}

}  // namespace kcds::runtime::terrain::ops
