/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "reone/game/swoopautopilot.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace reone {

namespace game {

namespace {

// Planning: three steering steps over 1.5 s, each full left .. full right.
constexpr float kSteerChoices[] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
constexpr float kStepSeconds[] = {0.25f, 0.5f, 0.75f};
// An obstacle's hitbump is widened by this much on each side for the plan:
// the plan's motion is a little simpler than the session's.
constexpr float kObstacleMargin = 1.0f;
// A pad counts as taken in a plan inside this share of the touching distance.
constexpr float kPadReachShare = 0.85f;
constexpr float kObstacleCost = 1000.0f;
constexpr float kPadValue = 100.0f;

struct Box {
    float minX, maxX, minY, maxY;
};

struct Pad {
    glm::vec3 position;
    glm::vec3 velocity;
    float reach;
};

float segmentPointDistance(const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &p) {
    glm::vec3 ab = b - a;
    float len2 = glm::dot(ab, ab);
    float t = len2 > 1e-6f ? glm::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return glm::length(a + ab * t - p);
}

} // namespace

void SwoopAutopilot::reset() {
    *this = SwoopAutopilot();
}

void SwoopAutopilot::update(const MinigameSession &session, const Reading &reading, MinigameInput &input) {
    const MinigameActor *player = session.player();
    if (!player) {
        return;
    }
    float dt = glm::max(reading.dt, 1e-3f);
    // A co-op client's copy carries the bike's place, not its lateral speed:
    // read that off the bike's movement.
    float lateral = session.lateralVelocity().x;
    if (reading.replica) {
        lateral = _hasLastX ? (player->position.x - _lastX) / dt : 0.0f;
    }
    _lastX = player->position.x;
    _hasLastX = true;

    _steer = planSteer(session, lateral, dt, reading.replica);
    input.steer = _steer;
    setMinigameShiftKey(input, updateShift(session, reading), reading.tsl);
}

bool SwoopAutopilot::updateShift(const MinigameSession &session, const Reading &reading) {
    float speed = session.playerSpeed();
    _steady = (speed == _lastSpeed) ? _steady + 1 : 0;
    _lastSpeed = speed;
    bool atTop;
    if (reading.replica) {
        // The client sees the speed only: it is steady at the gear's top.
        atTop = _steady >= kSteadyTicks;
    } else {
        atTop = speed >= session.maxSpeed() && !reading.countingDown;
    }
    if (_shift > 0) {
        if (--_shift == 0) {
            _shift = -kReleaseTicks;
        }
        return true;
    }
    if (_shift < 0) {
        ++_shift;
        return false;
    }
    if (!atTop) {
        return false;
    }
    // Held a few ticks, so that a co-op client's press reaches the host.
    _shift = kPressTicks - 1;
    if (_shift == 0) {
        _shift = -kReleaseTicks;
    }
    return true;
}

float SwoopAutopilot::planSteer(const MinigameSession &session, float lateralVelocity, float dt, bool replica) const {
    const MinigameActor *player = session.player();
    float top = session.movementPerSec();
    float speed = glm::max(session.playerSpeed(), 1.0f);
    // The K1 heartbeat sets the lateral acceleration to the speed (at most
    // 300); a co-op client's copy does not run it.
    float accel = replica ? glm::clamp(speed, 1.0f, 300.0f) : session.lateralAccel();
    if (top <= 0.0f || accel <= 0.0f) {
        return 0.0f;
    }
    float horizon = 0.0f;
    for (float step : kStepSeconds) {
        horizon += step;
    }
    // The courses run along +Y: the bike's world X is the track's X plus its offset.
    const glm::vec3 bike = player->position;
    float trackX = bike.x - session.offset().x;
    bool walls = session.tunnelInfinite().x == 0.0f;
    float lo = trackX + session.origin().x + session.tunnelNeg().x;
    float hi = trackX + session.origin().x + session.tunnelPos().x;
    float reachY = bike.y + speed * horizon + 10.0f;

    std::vector<Box> obstacles;
    std::vector<Pad> pads;
    const Pad *beyond = nullptr;
    float beyondY = std::numeric_limits<float>::max();
    for (const auto &actor : session.actors()) {
        if (actor.kind == MinigameActorKind::Obstacle && actor.hasHitbump) {
            // A hitbump above the bike is a roof over the track.
            if (actor.hitbumpMax.y < bike.y - 1.0f || actor.hitbumpMin.y > reachY || actor.hitbumpMin.z > bike.z) {
                continue;
            }
            obstacles.push_back({actor.hitbumpMin.x - kObstacleMargin, actor.hitbumpMax.x + kObstacleMargin,
                                 actor.hitbumpMin.y, actor.hitbumpMax.y});
        } else if (actor.kind == MinigameActorKind::Enemy && actor.trigger && !actor.dead) {
            if (actor.position.y < bike.y - 2.0f) {
                continue;
            }
            glm::vec3 velocity = (actor.position - actor.previousPosition) / dt;
            pads.push_back({actor.position, velocity, (player->sphereRadius + actor.sphereRadius) * kPadReachShare});
        }
    }
    // The first pad past the plan's end: the plan should end on its line.
    for (const auto &pad : pads) {
        if (pad.position.y > reachY - 10.0f && pad.position.y < beyondY) {
            beyondY = pad.position.y;
            beyond = &pad;
        }
    }

    float damping = accel / top;
    int steps[3];
    for (int i = 0; i < 3; ++i) {
        steps[i] = glm::max(1, static_cast<int>(kStepSeconds[i] / dt + 0.5f));
    }
    float bestScore = -std::numeric_limits<float>::max();
    float bestSteer = 0.0f;
    std::vector<bool> taken(pads.size());
    for (float u0 : kSteerChoices) {
        for (float u1 : kSteerChoices) {
            for (float u2 : kSteerChoices) {
                const float plan[3] = {u0, u1, u2};
                std::fill(taken.begin(), taken.end(), false);
                float x = bike.x;
                float v = lateralVelocity;
                glm::vec3 at = bike;
                float t = 0.0f;
                float score = 0.0f;
                bool crashed = false;
                for (int s = 0; s < 3 && !crashed; ++s) {
                    for (int k = 0; k < steps[s]; ++k) {
                        v += (accel * plan[s] - damping * v) * dt;
                        x += v * dt;
                        if (walls && (x < lo || x > hi)) {
                            x = glm::clamp(x, lo, hi);
                            v = 0.0f;
                        }
                        glm::vec3 next(x, at.y + speed * dt, at.z);
                        t += dt;
                        for (const auto &box : obstacles) {
                            bool crossesY = next.y >= box.minY && at.y <= box.maxY;
                            bool insideX = (next.x >= box.minX && next.x <= box.maxX) || (at.x >= box.minX && at.x <= box.maxX);
                            if (crossesY && insideX) {
                                score -= kObstacleCost * (2.0f - t / horizon);
                                crashed = true;
                                break;
                            }
                        }
                        for (size_t p = 0; p < pads.size() && !crashed; ++p) {
                            if (taken[p]) {
                                continue;
                            }
                            glm::vec3 padAt = pads[p].position + pads[p].velocity * t;
                            if (segmentPointDistance(at, next, padAt) < pads[p].reach) {
                                taken[p] = true;
                                score += kPadValue * (1.5f - t / horizon);
                            }
                        }
                        at = next;
                        if (crashed) {
                            break;
                        }
                    }
                }
                // End on the next pad's line, else near the middle of the track.
                float aimX = beyond ? beyond->position.x : trackX + session.origin().x;
                score -= glm::abs(at.x - aimX) * (beyond ? 1.0f : 0.2f);
                // Steady hands: a change of steering costs a little.
                score -= glm::abs(u0 - _steer) * 2.0f;
                if (score > bestScore) {
                    bestScore = score;
                    bestSteer = u0;
                }
            }
        }
    }
    return bestSteer;
}

} // namespace game

} // namespace reone
