#include "level_sim.hpp"
#include "bullet_catalog.hpp"
#include "../numeric/numeric.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace th95::scene {
namespace num = th95::numeric;
namespace {

void initializeLaserAnimations(LevelSimulation::Laser &laser,
                               const format::AnmTexture *animations,
                               uint16_t *seed, float timeScale)
{
    if (!animations) return;
    laser.body.bindGlobalSeed(seed);
    laser.body.start(*animations, bulletScript(laser.type, laser.color), 0, 0, 1, false);
    laser.body.interrupt(2);
    laser.body.update(timeScale);
    laser.body.setAdditive(true);
    laser.body.setRenderMode(1);
    laser.tail.bindGlobalSeed(seed);
    laser.tail.start(*animations, laser.color + 0xC2, 0, 0, 1, false);
    laser.tail.interrupt(2);
    laser.tail.update(timeScale);
    laser.tail.setAdditive(true);
    laser.tail.setRenderMode(1);
}

bool outsidePlayfield(float x, float y, float width)
{
    return num::add(x, width) <= -192.0f || num::sub(x, width) >= 192.0f ||
           num::add(y, width) <= 0.0f || num::sub(y, width) >= 448.0f;
}

} // namespace

void LevelSimulation::spawnStraightLaser(Enemy &enemy, Thread &thread,
                                         const format::EclCommand &command, bool aimed)
{
    const auto f = [&](int index) {
        return command.mask & (1u << index) ? variable(enemy, thread, int(command.number(index)))
                                            : command.number(index);
    };
    const auto n = [&](int index) {
        return command.mask & (1u << index) ? integerVariable(enemy, thread, command.integer(index))
                                            : command.integer(index);
    };
    Laser laser;
    laser.id = m_nextId++;
    laser.x = num::add(enemy.worldX, enemy.shotX);
    laser.y = num::add(enemy.worldY, enemy.shotY);
    laser.type = n(0);
    laser.color = n(1);
    laser.speed = f(2);
    const float angle = f(3);
    laser.angle = aimed ? normalizeAngle(num::add(angle,
        num::atan2(num::sub(playerY, laser.y), num::sub(playerX, laser.x))))
                        : normalizeAngle(angle);
    laser.maximumLength = f(4);
    laser.width = f(5);
    laser.state = Laser::Active;
    laser.tailOffset = laser.length > 0.0f ? 0.01f : 0.0f;
    laser.vx = num::mul(num::cos(laser.angle), laser.speed);
    laser.vy = num::mul(num::sin(laser.angle), laser.speed);
    initializeLaserAnimations(laser, m_bulletAnimations, &m_seed, timeScale);
    m_lasers.push_back(std::move(laser));
}

void LevelSimulation::spawnRotatingLaser(Enemy &enemy, Thread &thread,
                                         const format::EclCommand &command)
{
    const auto f = [&](int index) {
        return command.mask & (1u << index) ? variable(enemy, thread, int(command.number(index)))
                                            : command.number(index);
    };
    const auto n = [&](int index) {
        return command.mask & (1u << index) ? integerVariable(enemy, thread, command.integer(index))
                                            : command.integer(index);
    };
    Laser laser;
    laser.id = m_nextId++;
    laser.rotating = true;
    laser.speed = 8.0f;
    laser.x = num::add(enemy.worldX, enemy.shotX);
    laser.y = num::add(enemy.worldY, enemy.shotY);
    laser.type = n(0);
    laser.color = n(1);
    laser.angle = normalizeAngle(f(2));
    laser.maximumLength = f(3);
    laser.length = laser.maximumLength;
    laser.maximumWidth = f(4);
    laser.startupDuration = n(5);
    laser.growthDuration = n(6);
    laser.sustainDuration = n(7);
    laser.fadeDuration = n(8);
    laser.angularVelocity = normalizeAngle(f(9));
    laser.followPhotoTarget = (n(10) & 1) != 0;
    laser.state = Laser::Startup;
    laser.width = 2.0f;
    initializeLaserAnimations(laser, m_bulletAnimations, &m_seed, timeScale);
    m_lasers.push_back(std::move(laser));
}

void LevelSimulation::spawnMovingLaser(Enemy &enemy, Thread &thread,
                                       const format::EclCommand &command)
{
    const auto f = [&](int index) {
        return command.mask & (1u << index) ? variable(enemy, thread, int(command.number(index)))
                                            : command.number(index);
    };
    const auto n = [&](int index) {
        return command.mask & (1u << index) ? integerVariable(enemy, thread, command.integer(index))
                                            : command.integer(index);
    };
    // ECL 153 constructs the retail moving-laser object. Its first two
    // operands select the body/tail ANM pair; the remaining operands are the
    // angle, travel length/speed, width and four state durations.
    Laser laser;
    laser.id = m_nextId++;
    laser.rotating = true;
    laser.x = num::add(enemy.worldX, enemy.shotX);
    laser.y = num::add(enemy.worldY, enemy.shotY);
    laser.type = n(0);
    laser.color = n(1);
    laser.angle = normalizeAngle(f(2));
    laser.maximumLength = f(3);
    laser.length = 0.0f;
    laser.speed = 8.0f;
    laser.maximumWidth = f(4);
    laser.startupDuration = n(5);
    laser.growthDuration = n(6);
    laser.sustainDuration = n(7);
    laser.fadeDuration = n(8);
    laser.angularVelocity = normalizeAngle(f(9));
    laser.followPhotoTarget = (n(10) & 1) != 0;
    laser.state = Laser::Startup;
    laser.width = 2.0f;
    initializeLaserAnimations(laser, m_bulletAnimations, &m_seed, timeScale);
    m_lasers.push_back(std::move(laser));
}

void LevelSimulation::spawnAdvancedLaser(Enemy &enemy, Thread &thread,
                                          const format::EclCommand &command, int variant)
{
    const auto f = [&](int index) {
        return command.mask & (1u << index) ? variable(enemy, thread, int(command.number(index)))
                                            : command.number(index);
    };
    const auto n = [&](int index) {
        return command.mask & (1u << index) ? integerVariable(enemy, thread, command.integer(index))
                                            : command.integer(index);
    };
    Laser laser;
    laser.id = m_nextId++;
    laser.rotating = true;
    laser.x = num::add(enemy.worldX, enemy.shotX);
    laser.y = num::add(enemy.worldY, enemy.shotY);
    laser.type = n(0);
    laser.color = n(1);
    laser.angle = normalizeAngle(f(2));
    laser.maximumLength = f(3);
    laser.length = laser.maximumLength;
    laser.maximumWidth = f(4);
    laser.startupDuration = n(5);
    laser.growthDuration = n(6);
    laser.sustainDuration = n(7);
    laser.fadeDuration = n(8);
    laser.angularVelocity = normalizeAngle(f(9));
    laser.followPhotoTarget = (n(10) & 1) != 0;
    // 0x9B/0x9D carry moving-origin components in operands 11 and 12;
    // their fixed constructor parameter is respectively 2.0 and 5.0.
    laser.vx = f(11);
    laser.vy = f(12);
    laser.speed = variant == 155 ? 2.0f : 5.0f;
    laser.state = Laser::Startup;
    laser.width = 0.0f;
    initializeLaserAnimations(laser, m_bulletAnimations, &m_seed, timeScale);
    m_lasers.push_back(std::move(laser));
}

void LevelSimulation::spawnCallbackLaser(Enemy &enemy, Thread &thread, int sustain)
{
    // ECL 0x76 (opcode 118) sub-services 10, 14 and 17 (0x413DF0, 0x414090 and
    // 0x414290) all build the same LaserInf spec and differ only in the
    // sustain timer they store at spec +0x38 (40 / 300 / 120):
    //   position     enemy world position + shot offset
    //   spec +0x18   context float 10079 (beam angle)
    //   spec +0x20   context float 10080 (beam length), duplicated at +0x24
    //   spec +0x28   16.0f (target half width), +0x2C 8.0f (half width)
    //   spec +0x30   1, +0x34 15 (kind), +0x38 timer, +0x3C 6.0f
    // 0x41F380 copies that spec to object +0x50 and then seeds object +0x34
    // (angle), +0x38 (length), +0x40 (half width) and the state clock from it.
    // The observed retail timeline for LV6-4's beam (spawn tick 241) is
    // startup 1 frame, grow 15 frames from half width 0 to 16, active for the
    // spec timer (300 scaled frames), fade 6 frames down to 0.
    Laser laser;
    laser.id = m_nextId++;
    laser.x = num::add(enemy.worldX, enemy.shotX);
    laser.y = num::add(enemy.worldY, enemy.shotY);
    laser.angle = normalizeAngle(variable(enemy, thread, 10079));
    laser.length = laser.maximumLength = variable(enemy, thread, 10080);
    laser.width = 0.0f;
    laser.maximumWidth = 32.0f;
    laser.type = 15;
    laser.color = 0;
    laser.speed = 6.0f;
    laser.state = Laser::Startup;
    laser.startupDuration = 1;
    laser.growthDuration = 15;
    laser.sustainDuration = sustain;
    laser.fadeDuration = 6;
    laser.callbackBeam = true;
    laser.tailOffset = laser.length > 0.0f ? 0.01f : 0.0f;
    initializeLaserAnimations(laser, m_bulletAnimations, &m_seed, timeScale);
    m_lasers.push_back(std::move(laser));
}

void LevelSimulation::advanceLasers()
{
    const auto expired = [&](Laser &laser) {
        if (laser.erased) return true;
        if (laser.length < laser.maximumLength) {
            laser.length = num::add(laser.length, num::mul(timeScale, laser.speed));
            if (laser.length > laser.maximumLength) laser.length = laser.maximumLength;
        } else if (!laser.rotating && !laser.callbackBeam) {
            laser.tailOffset = num::add(laser.tailOffset, num::mul(timeScale, laser.speed));
            laser.x = num::add(laser.x, num::mul(laser.vx, timeScale));
            laser.y = num::add(laser.y, num::mul(laser.vy, timeScale));
            if (laser.terminalDistance > 0.0f &&
                laser.terminalDistance < num::add(laser.tailOffset, laser.length)) {
                laser.length = num::sub(laser.terminalDistance, laser.tailOffset);
                laser.maximumLength = laser.length;
                if (laser.length <= 0.0f) return true;
            }
        }

        // Callback beams reuse the rotating family's state clock: their lifetime
        // is the startup/grow/active/fade timer, not a playfield bounds test.
        if (laser.rotating || laser.callbackBeam) {
            laser.angle = normalizeAngle(num::add(laser.angle,
                num::mul(timeScale, laser.angularVelocity)));
            if (laser.followPhotoTarget) {
                if (const auto *target = photoTarget(0)) {
                    laser.x = target->x;
                    laser.y = target->y;
                }
            }
            laser.x = num::add(laser.x, num::mul(laser.vx, timeScale));
            laser.y = num::add(laser.y, num::mul(laser.vy, timeScale));
            switch (laser.state) {
            case Laser::Startup:
                if (int(laser.timer) >= laser.startupDuration) {
                    laser.timer = 0;
                    laser.state = Laser::Growing;
                }
                break;
            case Laser::Growing:
                if (int(laser.timer) >= laser.growthDuration) {
                    laser.timer = 0;
                    laser.state = Laser::Active;
                    laser.width = laser.maximumWidth;
                } else {
                    laser.width = num::narrow(num::wide(laser.timer) * laser.maximumWidth /
                                               laser.growthDuration);
                    break;
                }
                [[fallthrough]];
            case Laser::Active:
                if (int(laser.timer) >= laser.sustainDuration) {
                    laser.timer = 0;
                    laser.state = Laser::Fading;
                } else {
                    break;
                }
                [[fallthrough]];
            case Laser::Fading:
                if (int(laser.timer) >= laser.fadeDuration) return true;
                laser.width = num::narrow(num::wide(laser.maximumWidth) -
                    num::wide(laser.timer) * laser.maximumWidth / laser.fadeDuration);
                break;
            }
        } else {
            const float endpointX = num::add(laser.x, num::mul(num::cos(laser.angle), laser.length));
            const float endpointY = num::add(laser.y, num::mul(num::sin(laser.angle), laser.length));
            if (outsidePlayfield(laser.x, laser.y, laser.width) &&
                outsidePlayfield(endpointX, endpointY, laser.width)) return true;
        }

        if (const auto *sprite = m_bulletAnimations ?
                m_bulletAnimations->sprite(laser.body.spriteId()) : nullptr) {
            if (sprite->w > 0.0f && sprite->h > 0.0f)
                laser.body.setScale(num::div(laser.width, sprite->w),
                                    num::div(laser.length, sprite->h));
        }
        laser.body.update(timeScale);
        laser.body.setOffset(num::add(320.0f, laser.x), num::add(16.0f, laser.y));
        laser.body.setRotation(normalizeAngle(num::add(laser.angle, 1.5707964f)));
        // The centered sprite renderer needs a half-length displacement to
        // reproduce the retail body's rear anchor without moving its origin.
        const float halfLength = num::div(laser.length, 2.0f);
        laser.body.setPosition(num::mul(num::cos(laser.angle), halfLength),
                               num::mul(num::sin(laser.angle), halfLength));
        if (laser.tailOffset == 0.0f) laser.tail.update(timeScale);
        laser.tail.setOffset(num::add(320.0f, laser.x), num::add(16.0f, laser.y));
        if (laser.rotating || laser.callbackBeam)
            laser.timer = num::add(laser.timer, timeScale > .99f ? 1.0f : timeScale);
        return false;
    };
    m_lasers.erase(std::remove_if(m_lasers.begin(), m_lasers.end(), expired), m_lasers.end());
}

bool LevelSimulation::laserHitsPlayer(const Laser &laser) const
{
    // Callback beams are photo scenery: retail's per-object player test against
    // them only feeds the shutter's "player in frame" hint, so they never apply
    // the laser damage path.
    if (laser.callbackBeam) return false;
    if (laser.length <= 16.0f) return false;
    if (laser.rotating) {
        if (laser.state != Laser::Growing && laser.state != Laser::Active) return false;
    } else if (laser.width <= 3.0f) {
        return false;
    }
    const float cosine = num::cos(laser.angle), sine = num::sin(laser.angle);
    const float originX = num::add(laser.x, num::mul(cosine, 8.0f));
    const float originY = num::add(laser.y, num::mul(sine, 8.0f));
    const float dx = num::sub(playerX, originX), dy = num::sub(playerY, originY);
    const float localX = num::add(num::mul(dx, cosine), num::mul(dy, sine));
    const float localY = num::sub(num::mul(dy, cosine), num::mul(dx, sine));
    const float halfWidth = laser.width < 32.0f ? num::mul(laser.width, 0.5f)
                                               : num::sub(laser.width, 16.0f);
    const float length = num::sub(laser.length, 16.0f);
    const float hurtbox = num::mul(m_hit, 0.5f);
    const float minX = num::sub(localX, hurtbox), maxX = num::add(localX, hurtbox);
    const float minY = num::sub(localY, hurtbox), maxY = num::add(localY, hurtbox);
    return minX <= length && maxX >= 0.0f &&
           maxY >= num::div(num::sub(0.0f, halfWidth), 2.0f) &&
           minY <= num::div(halfWidth, 2.0f);
}

int LevelSimulation::laserPhotoCount() const
{
    // Both laser classes share virtual 5 (0x41E750). Its samples are points,
    // independent of laser width and startup state, starting six pixels from
    // the rear and advancing by twelve with a strict final endpoint test.
    int count = 0;
    const float left = num::sub(cameraX, num::mul(photoWidth, .5f));
    const float right = num::add(cameraX, num::mul(photoWidth, .5f));
    const float top = num::sub(cameraY, num::mul(photoHeight, .5f));
    const float bottom = num::add(cameraY, num::mul(photoHeight, .5f));
    for (const auto &laser : m_lasers) {
        if (laser.erased) continue;
        const float vx = num::narrow(num::cosExtended(num::wide(laser.angle)) * 6.0L);
        const float vy = num::narrow(num::sinExtended(num::wide(laser.angle)) * 6.0L);
        float x = num::add(laser.x, vx), y = num::add(laser.y, vy);
        for (float distance = 6; num::wide(distance) + 6 < laser.length; distance += 12) {
            if (x >= left && x <= right && y >= top && y <= bottom) ++count;
            x = num::add(x, num::add(vx, vx));
            y = num::add(y, num::add(vy, vy));
        }
    }
    return count;
}

void LevelSimulation::eraseLasers()
{
    // 0x41DFA0 walks the pre-existing linked list, then each class's virtual 6
    // (0x41E9C0 / 0x41FA10) cuts captured runs and appends surviving fragments.
    static constexpr unsigned tints[] = {
        0xff808080,0xffff0000,0xffff0000,0xff800080,0xff800080,0xff0000ff,
        0xff0000ff,0xff008080,0xff008080,0xff00ff00,0xff00ff00,0xff00ff00,
        0xff808000,0xff808000,0xff808000,0xff808080};
    const float left = num::sub(m_eraseX, m_eraseHalfWidth);
    const float right = num::add(m_eraseX, m_eraseHalfWidth);
    const float top = num::sub(m_eraseY, m_eraseHalfHeight);
    const float bottom = num::add(m_eraseY, m_eraseHalfHeight);
    std::vector<Laser> fragments;
    for (auto &laser : m_lasers) {
        if (laser.erased) continue;
        const float vx = num::narrow(num::cosExtended(num::wide(laser.angle)) * 6.0L);
        const float vy = num::narrow(num::sinExtended(num::wide(laser.angle)) * 6.0L);
        const float stepX = num::add(vx, vx), stepY = num::add(vy, vy);
        float x = num::add(laser.x, vx), y = num::add(laser.y, vy);
        std::vector<bool> captured;
        int count = 0;
        for (float distance = 6; num::wide(distance) + 6 < laser.length; distance += 12) {
            const bool inside = x >= left && x <= right && y >= top && y <= bottom;
            captured.push_back(inside);
            if (inside) {
                ++count;
                const unsigned tint = tints[std::clamp(laser.color, 0, 15)];
                EffectEvent burst{294, x, y, 0, tint};
                burst.shutterBurst = true;
                m_pendingShutterBursts.push_back({burst, num::add(timeScale, timeScale)});
                spawnChargeItem(x, y, tint);
            }
            x = num::add(x, stepX); y = num::add(y, stepY);
        }
        if (!count) continue;
        const int samples = int(captured.size());
        if (!laser.rotating && count == samples) {
            laser.erased = true;
            continue;
        }
        const float originX = laser.x, originY = laser.y;
        int index = 0;
        while (index < samples && captured[index]) ++index;
        if (laser.rotating) {
            if (index) laser.length = 0;
            else {
                while (index < samples && !captured[index]) ++index;
                if (index == samples) continue;
                laser.length = float(index) * 12;
            }
        } else {
            if (index) {
                laser.x = num::narrow(num::wide(stepX) * index + laser.x);
                laser.y = num::narrow(num::wide(stepY) * index + laser.y);
                laser.length = num::narrow(num::wide(laser.length) - index * 12.0L);
                laser.maximumLength = laser.length;
                laser.tailOffset = float(index) * 12;
            }
            int run = 0;
            while (index < samples && !captured[index]) { ++index; ++run; }
            if (index == samples) continue;
            // A callback beam keeps its original maximum length: retail only
            // shortens the visible part and lets the object grow it back at its
            // own speed, so the maximum must survive the cut.
            if (!laser.callbackBeam)
                laser.maximumLength = num::narrow(num::wide(laser.maximumLength) -
                    (num::wide(laser.length) - run * 12.0L));
            laser.length = float(run) * 12;
        }
        while (index < samples) {
            while (index < samples && captured[index]) ++index;
            if (index == samples) break;
            const int start = index;
            while (index < samples && !captured[index]) ++index;
            if (m_lasers.size() + fragments.size() >= 256) continue;
            Laser fragment;
            fragment.id = m_nextId++;
            fragment.type = laser.type; fragment.color = laser.color;
            fragment.x = num::narrow(num::wide(stepX) * start + originX);
            fragment.y = num::narrow(num::wide(stepY) * start + originY);
            fragment.angle = laser.angle;
            fragment.width = laser.width;
            fragment.speed = laser.rotating ? 8.0f : laser.speed;
            fragment.length = fragment.maximumLength = float(index - start) * 12;
            fragment.terminalDistance = laser.rotating
                ? num::narrow(num::wide(laser.maximumLength) - start * 12.0L)
                : laser.terminalDistance;
            fragment.tailOffset = .01f;
            fragment.vx = num::narrow(num::cosExtended(num::wide(fragment.angle)) * fragment.speed);
            fragment.vy = num::narrow(num::sinExtended(num::wide(fragment.angle)) * fragment.speed);
            initializeLaserAnimations(fragment, m_bulletAnimations, &m_seed, timeScale);
            fragments.push_back(std::move(fragment));
        }
    }
    for (auto &fragment : fragments) m_lasers.push_back(std::move(fragment));
}

void LevelSimulation::cancelLasers()
{
    // 0x41F140 / 0x420100 emits one 294 burst per 12-pixel sample;
    // cancellation does not create charge items.
    static constexpr unsigned tints[] = {
        0xff808080,0xffff0000,0xffff0000,0xff800080,0xff800080,0xff0000ff,
        0xff0000ff,0xff008080,0xff008080,0xff00ff00,0xff00ff00,0xff00ff00,
        0xff808000,0xff808000,0xff808000,0xff808080};
    for (auto &laser : m_lasers) {
        if (laser.erased) continue;
        const float vx = num::narrow(num::cosExtended(num::wide(laser.angle)) * 6.0L);
        const float vy = num::narrow(num::sinExtended(num::wide(laser.angle)) * 6.0L);
        float x = num::add(laser.x, vx), y = num::add(laser.y, vy);
        for (float distance = 6; num::wide(distance) + 6 < laser.length; distance += 12) {
            EffectEvent burst{294, x, y, 0, tints[std::clamp(laser.color, 0, 15)]};
            burst.shutterBurst = true;
            m_pendingShutterBursts.push_back({burst, timeScale});
            x = num::add(x, num::add(vx, vx));
            y = num::add(y, num::add(vy, vy));
        }
        laser.erased = true;
    }
}

} // namespace th95::scene
