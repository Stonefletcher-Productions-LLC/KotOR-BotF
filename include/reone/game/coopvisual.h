/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>

#include <glm/vec3.hpp>

#include "reone/game/types.h"

namespace reone {

namespace game {

/**
 * One application of upstream's VisualEffect on the host, as the co-op
 * session relays it (VfxApply): a guest presents the same row with the same
 * effect code on its own copy of the target. The host's effect holds it;
 * ended is set when the application is removed (its cessation begins), and
 * its release (the effect gone) ends it too.
 */
struct CoopVisualApplication {
    int row {0};
    uint32_t targetId {0};   /**< 0: the area */
    uint32_t sourceId {0};   /**< the beam's effector or the creator; 0: none */
    int sourceBodyNode {0};  /**< BodyNode a beam leaves from */
    DurationType durationType {DurationType::Instant};
    float duration {0.0f};
    bool miss {false};
    glm::vec3 missPoint {0.0f}; /**< where a missed visual is aimed, as the host drew it */
    bool ended {false};
};

} // namespace game

} // namespace reone
