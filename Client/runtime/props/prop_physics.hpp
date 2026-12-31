// A rigid prop's body through the game's physics, WHGame 1.5.5.
//
//   CEntity          vtable slot 79 GetPhysics: its IPhysicalEntity
//   CRigidEntity: slot 6 GetStatus, slot 7 Action
//   pe_action        the type at + 0; an unused float holds 0xFFBFFFFF (the game tests the bits
//                    against 0xFFA00000), an unused int 0x80000000
//     impulse (2)    impulse + 4, angular impulse + 16, point + 28, part id + 40, part + 44,
//                    apply time + 48 (0: now), source + 52
//     awake (8)      awake + 4, minimum awake time + 8 (CPhysicalEntity's, which calls Awake)
//     velocity (10)  part + 4, part id + 8, v + 12, w + 24, around the pivot + 36
//   pe_status        awake (7): lag + 4, the result is whether the body moves; dynamics (8): its
//                    velocity at + 12, its mass at + 76
//
//   pe_params        collision class (26): what the body is + 4 and what it ignores + 8, bits added
//                    after its own are masked with + 16 and + 20. Two bodies pass through each
//                    other when one is what the other ignores. A character is 4, its jointed
//                    body 8.
//
// Engine thread.
#pragma once

#include <array>

namespace kcds::runtime::props::physics {

// The entity's physical body, or null.
void* body_of(void* entity);

// Pushes the body: an impulse (kg m/s) with an angular impulse (kg m^2/s) on top, at the point
// in world space when there is one (else the centre of mass). Wakes it.
bool push(void* body, const std::array<float, 3>& impulse, const std::array<float, 3>& angular,
          const float* point);

// Sets the body's velocity (m/s) and spin (rad/s) outright. Wakes it.
bool set_velocity(void* body, const std::array<float, 3>& velocity,
                  const std::array<float, 3>& spin);

// Lets the body pass through every character, or meet them again; it always meets the world and
// other things.
bool pass_characters(void* body, bool pass = true);

// Wakes the body where it lies, or puts it to sleep where it is.
bool set_awake(void* body, bool awake);

// Whether the body moves (it sleeps once it came to rest).
bool awake(void* body);

// The body's mass in kilograms; 0 for none (a mesh whose collision carries no mass).
float mass(void* body);

// Whether the body has a part, that is, any collision: its first part's pe_params_part (type 6,
// 160 bytes, built by the game's own constructor; part + 8) read with GetParams (slot 5).
bool has_parts(void* body);

// The body's velocity in m/s; false (and none) when it has none.
bool velocity(void* body, std::array<float, 3>& out);

// The middle of the ground the body's box covers in the world; false when the body gives none. A
// soft body's box does not follow it.
bool lies_at(void* body, std::array<float, 3>& out);

}  // namespace kcds::runtime::props::physics
