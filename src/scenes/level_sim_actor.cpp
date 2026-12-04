#include "level_sim.hpp"
#include "bullet_catalog.hpp"
#include "../numeric/numeric.hpp"
#include <algorithm>
#include <cmath>

namespace th95::scene {
namespace {

float easing(float x, int mode)
{
    x = numeric::max(x, 0.0f);
    if (mode == 1) return numeric::mul(x, x);
    if (mode == 2) return numeric::mul(numeric::mul(x, x), x);
    if (mode == 3) return numeric::mul(numeric::mul(numeric::mul(x, x), x), x);
    const float inverse = numeric::sub(1, x);
    if (mode >= 4 && mode <= 6) {
        float power = numeric::mul(inverse, inverse);
        for (int exponent = 2; exponent < mode - 2; ++exponent)
            power = numeric::mul(power, inverse);
        return numeric::sub(1, power);
    }
    return x;
}

// The ECL interpolator's own easing switch (0x41E7F8) is a separate table from
// the movement easing above.
float interpolatorEasing(float progress, int easing)
{
    switch (easing) {
    case 1: return progress * progress;
    case 2: return progress * progress * progress;
    case 3: return progress * progress * progress * progress;
    case 4: progress = 1.0f - progress; progress *= progress; return 1.0f - progress;
    case 5: progress = 1.0f - progress; progress = progress * progress * progress;
        return 1.0f - progress;
    case 6: progress = 1.0f - progress; progress *= progress * progress * progress;
        return 1.0f - progress;
    default: return progress;
    }
}

float interpolateLinear(float start, float end, float progress)
{
    return numeric::narrow((numeric::wide(end) - start) * progress + start);
}

float interpolateHermite(const float *parameter, float t)
{
    const float weight0 = (t - 1.0f) * (t - 1.0f) * (2.0f * t + 1.0f);
    const float weight1 = t * t * (3.0f - 2.0f * t);
    const float weight2 = (1.0f - t) * (1.0f - t) * t;
    const float weight3 = (t - 1.0f) * t * t;
    return weight0 * parameter[0] + weight1 * parameter[1] + weight2 * parameter[2] +
           weight3 * parameter[3];
}

} // namespace

const LevelSimulation::Enemy *LevelSimulation::photoTarget(int slot) const
{
    if (slot < 0 || slot >= int(m_photoTargets.size())) return nullptr;
    const unsigned id = m_photoTargets[std::size_t(slot)];
    if (!id) return nullptr;
    for (const auto &enemy : m_enemies)
        if (enemy.alive && enemy.id == id) return &enemy;
    return nullptr;
}

void LevelSimulation::setEnemyScript(Enemy &enemy, int slot, int script)
{
    if (slot < 0 || slot >= int(enemy.visualScripts.size())) return;
    enemy.visualScripts[std::size_t(slot)] = script;
    if (m_enemyEffectAnimations && script >= 0) {
        auto &visual = enemy.visuals[std::size_t(slot)];
        visual.bindGlobalSeed(&m_seed);
        // 0x43A0C0 calls 0x43A600 before returning: the time-zero
        // instructions (including RNG) execute at the ECL instruction.
        visual.start(*m_enemyEffectAnimations, script, 0, 0, 1, true, timeScale);
    }
    // Slot zero is the primary animation: the renderer's boss-direction logic
    // and the photo scripts both address it through `animation`.
    if (slot == 0) enemy.animation = script;
}

void LevelSimulation::advanceInterpolation(Enemy &enemy, Thread &thread)
{
    // 0x41E7F8 tail: every installed slot advances its timer, clamps it to the
    // duration, eases the ratio and writes the target variable. Clearing the
    // callback on the final tick is what frees the slot for a new install.
    const float savedX = enemy.x, savedY = enemy.y;
    bool restorePosition = false;
    for (auto &slot : thread.interpolation) {
        if (!slot.active) continue;
        slot.timer = numeric::add(slot.timer, timeScale);
        if (slot.duration > 0 && slot.timer >= slot.duration) slot.timer = slot.duration;
        const float progress = slot.duration > 0
            ? interpolatorEasing(float(slot.timer) / float(slot.duration), slot.easing)
            : 1.0f;
        // Slot parameters are resolved through the variable stream, so a
        // parameter pointing at an RNG variable draws on every tick.
        float parameter[4];
        for (int index = 0; index < 4; ++index) {
            const float raw = slot.parameters[index];
            const int id = int(raw);
            parameter[index] = (id >= 10000 && id <= 10085)
                ? variable(enemy, thread, id) : raw;
        }
        const float value = slot.callbackIndex >= 7
            ? interpolateHermite(parameter, progress)
            : interpolateLinear(parameter[0], parameter[1], progress);
        assign(enemy, thread, int(slot.affectedVariable), value, false);
        if (slot.affectedVariable == 10026.0f || slot.affectedVariable == 10027.0f ||
            slot.affectedVariable == 10028.0f)
            restorePosition = true;
        if (slot.duration <= 0 || slot.timer >= slot.duration) slot.active = false;
    }
    if (restorePosition) {
        // Writing a call-parameter float is how retail ECL scripts nudge the
        // enemy position; the tail turns the delta into velocity and puts the
        // position back so movement code stays authoritative.
        enemy.vx = enemy.x - savedX;
        enemy.vy = enemy.y - savedY;
        enemy.angle = numeric::atan2(enemy.vy, enemy.vx);
        enemy.x = savedX;
        enemy.y = savedY;
    }
}

void LevelSimulation::runCallback(Enemy &enemy, Thread &thread, int callback)
{
    if (callback >= 2 && callback <= 5) {
        // 0x4134A0..0x413990. Context +96 is counter 10022; +112/+116
        // are scratch floats 10079/10080. ANM replacement leaves the bullet's
        // polar speed/angle and active extensions intact.
        std::vector<Bullet *> ordered;
        for (auto &bullet : m_bullets)
            if (bullet.alive && (callback == 3 || bullet.group == thread.counters[2]))
                ordered.push_back(&bullet);
        std::sort(ordered.begin(), ordered.end(), [](const auto *a, const auto *b) {return a->slot < b->slot;});
        for (auto *entry : ordered) {
            auto &bullet = *entry;
            if (callback == 5) {
                if (bullet.controlFlags & 0x10) {
                    bullet.animation.cancelPositionTween();
                    bullet.animation.setAlpha(64);
                    bullet.animation.animateAlpha(255, 30);
                }
                continue;
            }
            if (m_bulletAnimations) {
                bullet.animation.bindGlobalSeed(&m_seed);
                bullet.animation.start(*m_bulletAnimations,
                    bulletScript(bullet.type, bullet.color) + (callback == 3 ? 0 : 16), 0, 0, 1, true, timeScale);
                bullet.animation.interrupt(2);
            }
            const float angle = callback == 2 ? thread.scratch[2] : callback == 3 ? bullet.angle
                : numeric::add(bullet.angle, thread.scratch[2]);
            const float speed = callback == 3 || (callback == 4 && thread.scratch[3] <= -999)
                ? bullet.speed : thread.scratch[3];
            bullet.vx = numeric::narrow(numeric::cosExtended(numeric::wide(angle)) * speed);
            bullet.vy = numeric::narrow(numeric::sinExtended(numeric::wide(angle)) * speed);
            bullet.controlFlags = callback == 3 ? (bullet.controlFlags | 2) & ~0x10
                                               : (bullet.controlFlags & ~2) | 0x10;
            if (callback == 4) {
                bullet.animation.update(timeScale);
                bullet.animation.cancelPositionTween();
                bullet.animation.setAlpha(255);
                bullet.animation.animateAlpha(64, 1);
            }
        }
        return;
    }
    if (callback == 7) {
        const float x = numeric::add(320.0f,
            numeric::add(enemy.x, numeric::mul(numeric::cos(enemy.angle), 24.0f)));
        const float y = numeric::add(16.0f,
            numeric::add(enemy.y, numeric::mul(numeric::sin(enemy.angle), 24.0f)));
        auto first = std::find_if(m_independentAnimations.begin(), m_independentAnimations.end(),
            [&](const auto &entry) {
                return entry.id == enemy.independentAnimations[0] && entry.animation.alive();
            });
        if (first == m_independentAnimations.end()) return;
        first->animation.setOffset(x, y);
        first->animation.setRotation(enemy.angle);
        for (auto &entry : m_independentAnimations) {
            if (entry.id != enemy.independentAnimations[1] || !entry.animation.alive()) continue;
            entry.animation.setOffset(x, y);
            entry.animation.setRotation(first->animation.rotation());
            break;
        }
        return;
    }
    if (callback == 11) {
        timeScale = thread.floats[7];
        return;
    }
    if (callback == 10 || callback == 14 || callback == 17) {
        // 0x413DF0 / 0x414090 / 0x414290. Each spawns one photo-capturable
        // laser beam in the LaserInf manager. Only the sustain timer differs
        // (40 / 300 / 120); the beam geometry comes from the enemy position and
        // context floats 10079/10080, so a shutter scores ten points per
        // 12-pixel sample inside the frame and the erase pass must consume the
        // same particle draws.
        spawnCallbackLaser(enemy, thread, callback == 10 ? 40 : callback == 14 ? 300 : 120);
        return;
    }
    if (callback == 9) {
        // 0x413DA0 passes the enemy's effect block (enemy+0x280C) to
        // 0x436DD0 with kind 7, which registers the 0x4374B0 effect. The block
        // words map to ECL variables 10000..10003 (block+0x18..0x24):
        //   +0x18 magnitude, +0x1C grow, +0x20 hold, +0x24 fade.
        // 0x4374B0 (0x41B8A0 advances its clock once per level tick) draws two
        // values while the integer elapsed counter is below grow+hold+fade and
        // retires afterwards. The creation tick already counts as elapsed 1, so
        // the emitter produces grow+hold+fade-1 draws. LV6-5's script 3 sets
        // 60/30/60, i.e. 149 draws, then stops consuming the global stream.
        const int lifetime = thread.integers[1] + thread.integers[2] + thread.integers[3];
        m_particleTrailTotal = lifetime > 0 ? lifetime : 0;
        m_particleTrailElapsed = 0;
        return;
    }
    if (callback == 18 || callback == 19) {
        // 0x414430 / 0x4144E0. Both also interrupt the two declaration-backdrop
        // ANM handles (2 for 18, 3 for 19) and re-enter their VM: label 2 is the
        // dim attack state (alpha 32, colour 128/128/255, no spin) and label 3
        // the bright entrance state (alpha 255, white, spinning). Callback 18
        // additionally resets the global time scale (0x4BDED8) to 1.0f
        // (0x4144C3) and sets level+252 bit 0x400 (0x4144E0 clears it at
        // 0x4144D8): the player task returns before movement, camera or charge.
        if (callback == 18) {
            m_playerLock = true;
            timeScale = 1.0f;
        } else {
            m_playerLock = false;
        }
        // Scripts 1003/1004 are presentation signals consumed by the level
        // update, which applies the interrupt to the matching backdrop rows.
        m_effects.push_back({callback == 18 ? 1003 : 1004, enemy.x, enemy.y, enemy.id});
        return;
    }
    if (callback == 20) {
        // 0x414580, installed by ECL 0x77 (op 119) on the boss's declaration
        // block and called once per enemy tick by 0x40F375.
        //   block+0x60 != 0 -> decrement; the step that lands exactly on 60
        //   releases the player (level+0xFC bit 0x400 cleared) and plays 15.
        //   Then, while the player is free, the timer is zero, the player is
        //   aiming (camera state 1) and 0x4339F0 finds a boss overlapping the
        //   aim box, lock the player, play 38, force the time scale to 1.0 and
        //   arm 120 frames. LV7-7 locks on tick 484 and releases on 545, which
        //   is exactly where retail fires its automatic shutter.
        int &timer = thread.counters[2];
        if (timer > 0) {
            --timer;
            if (timer == 60) {
                m_playerLock = false;
                sound(15, 0, true);
            }
        }
        if (!m_playerLock && timer == 0 && cameraState == 1 && aimBoxHasBoss()) {
            m_playerLock = true;
            sound(38, 0, true);
            timeScale = 1.0f;
            timer = 120;
            // 0x414580 also lunges the boss onto one edge of the current aim
            // box. The target x is the camera centre shifted by 0.6 of the
            // live photo width (side chosen by the camera's sign); the target y
            // is 64 units above or below the boss, whichever side faces away
            // from the player, with one global draw picking the magnitude.
            const float random = unit();
            const float offset = numeric::mul(photoWidth, .6f);
            const float targetX = cameraX >= 0 ? numeric::sub(cameraX, offset)
                                               : numeric::add(offset, cameraX);
            const float targetY = playerY >= enemy.y
                                      ? numeric::sub(enemy.y, numeric::mul(random, 64.0f))
                                      : numeric::add(numeric::mul(random, 64.0f), enemy.y);
            enemy.startX = enemy.worldX;
            enemy.startY = enemy.worldY;
            enemy.deltaX = numeric::sub(targetX, enemy.worldX);
            enemy.deltaY = numeric::sub(targetY, enemy.worldY);
            enemy.moveDuration = 60.0f;
            enemy.moveTime = enemy.moveDuration;
            enemy.ease = 4;
            enemy.moveMode = 2;
            enemy.vx = enemy.vy = 0;
            enemy.angularVelocity = 0;
            enemy.acceleration = 0;
        }
        return;
    }
    if (callback == 21) {
        // 0x414930 sweeps the whole bullet pool and rewrites every live bullet
        // whose group (+0x330) matches the ECL counter 10022 of the running
        // context: extension mask and active services are dropped and the
        // speed is forced to 4.5 before the velocity is rebuilt from the
        // existing polar angle. LV8-8 script 6 uses it as a one-shot phase
        // change (op 118 21 after op 6 10022, 1).
        for (auto &bullet : m_bullets) {
            if (!bullet.alive || bullet.group != thread.counters[2]) continue;
            bullet.flags = 0;
            bullet.active.clear();
            bullet.speed = 4.5f;
            bullet.vx = numeric::narrow(numeric::cosExtended(numeric::wide(bullet.angle)) * 4.5f);
            bullet.vy = numeric::narrow(numeric::sinExtended(numeric::wide(bullet.angle)) * 4.5f);
        }
        return;
    }
    if (callback == 8) {
        if (!m_enemyEffectAnimations) return;
        const auto &pose = enemy.visuals[0];
        const int script = thread.counters[2];
        auto &marker = m_independentAnimations.emplace_back();
        marker.id = m_nextId++;
        if (!marker.animation.start(*m_enemyEffectAnimations, script, 0, 0, 1, true, timeScale)) {
            m_independentAnimations.pop_back();
            return;
        }
        marker.animation.setOffset(numeric::add(320, enemy.x), numeric::add(16, enemy.y));
        marker.animation.setSprite(pose.spriteId());
        marker.animation.setScale(std::copysign(marker.animation.scaleX(), pose.scaleX()),
                                  std::copysign(marker.animation.scaleY(), pose.scaleY()));
        marker.animation.setRotation(pose.rotationX(), pose.rotationY(), pose.rotation());
        return;
    }
    if (callback == 12 || callback == 13) {
        // 0x413FC0 / 0x414020. Both look up the two player-owned object ids
        // stored at global+0x1FE4/+0x1FE8 and write a label to each object's
        // +0x22E (2 for callback 12, 3 for callback 13). The only gameplay-
        // relevant side effect is in callback 13: it resets the global time
        // scale (0x4BDED8) to 1.0f at 0x414078. The label writes drive ANM
        // presentation and consume no RNG.
        if (callback == 13) timeScale = 1.0f;
        return;
    }
    if (callback == 15 || callback == 16) {
        // 0x414230 / 0x414260: player object flag |= 0x200 (presentation).
        return;
    }
    if (callback != 6) {
        recordFault(vm::Fault::MissingService, 119, 0, callback);
        return;
    }
    // 0x413AA0 writes next frame's player scale and follows the first handle.
    const auto dx = numeric::wide(playerX) - enemy.x;
    const auto dy = numeric::wide(playerY) - enemy.y;
    const float distanceSquared = numeric::narrow(dx * dx + dy * dy);
    if (distanceSquared < 1024) m_playerSpeedScale = .25f;
    else if (distanceSquared < 4096)
        m_playerSpeedScale = numeric::narrow((numeric::wide(distanceSquared) - 1024) /
                                             3072 * .75L + .25L);
    for (auto &entry : m_independentAnimations)
        if (entry.id == enemy.independentAnimations[0] && entry.animation.alive())
            entry.animation.setOffset(numeric::add(320, enemy.x), numeric::add(16, enemy.y));
}

void LevelSimulation::advanceEnemyPolarVelocity(Enemy &enemy)
{
    enemy.angle = normalizeAngle(
        numeric::add(enemy.angle, numeric::mul(enemy.angularVelocity, timeScale)));
    enemy.speed = numeric::add(enemy.speed, numeric::mul(enemy.acceleration, timeScale));
}

void LevelSimulation::prepareEnemyMovement(Enemy &enemy)
{
    if (enemy.moveMode == 1) {
        advanceEnemyPolarVelocity(enemy);
        enemy.vx = numeric::narrow(numeric::cosExtended(numeric::wide(enemy.angle)) * enemy.speed);
        enemy.vy = numeric::narrow(numeric::sinExtended(numeric::wide(enemy.angle)) * enemy.speed);
    }
    if (enemy.moveMode == 2) {
        enemy.moveTime = numeric::sub(enemy.moveTime, timeScale);
        const float progress = easing(enemy.moveDuration > 0
                                          ? numeric::sub(1, numeric::div(enemy.moveTime, enemy.moveDuration))
                                          : 1.0f,
                                      enemy.ease);
        const float targetX = numeric::add(enemy.startX, numeric::mul(enemy.deltaX, progress));
        const float targetY = numeric::add(enemy.startY, numeric::mul(enemy.deltaY, progress));
        enemy.vx = numeric::sub(targetX, enemy.x);
        enemy.vy = numeric::sub(targetY, enemy.y);
        enemy.angle = numeric::atan2(enemy.vy, enemy.vx);
        if (int(enemy.moveTime) <= 0) {
            // 0x412970 snaps to the un-eased endpoint even when a fractional
            // countdown still has a positive remainder below one.
            enemy.x = numeric::add(enemy.startX, enemy.deltaX);
            enemy.y = numeric::add(enemy.startY, enemy.deltaY);
            enemy.moveMode = 0;
            enemy.vx = enemy.vy = 0;
        }
    }
    if (enemy.directionScripts[1] >= 0) {
        const int direction = enemy.vx < -.01f ? 1 : enemy.vx > .01f ? 2 : 0;
        if (direction != enemy.lastDirection) {
            const int slot = direction == 1 ? 1 : direction == 2 ? 2
                : enemy.lastDirection == 1 ? 3 : enemy.lastDirection == 2 ? 4 : 0;
            setEnemyScript(enemy, 0, enemy.directionScripts[slot]);
            enemy.lastDirection = direction;
        }
    }
}

void LevelSimulation::move(Enemy &enemy)
{
    prepareEnemyMovement(enemy);
    enemy.x = numeric::mulAdd(enemy.vx, timeScale, enemy.x);
    enemy.y = numeric::mulAdd(enemy.vy, timeScale, enemy.y);
    if (enemy.boundsEnabled) {
        enemy.x = numeric::clamp(enemy.x, enemy.minX, enemy.maxX);
        enemy.y = numeric::clamp(enemy.y, enemy.minY, enemy.maxY);
    }
    enemy.cooldown = numeric::max(0.0f, numeric::sub(enemy.cooldown, timeScale));
    enemy.warning = numeric::max(0.0f, numeric::sub(enemy.warning, timeScale));
    // 0x415970 uses the current primary sprite's full scaled dimensions,
    // before advancing its ANM. ECL 81 bit 4 enables this check.
    if (enemy.boundsCheck) {
        const auto &visual = enemy.visuals[0];
        const auto *sprite = m_enemyEffectAnimations
            ? m_enemyEffectAnimations->sprite(visual.spriteId()) : nullptr;
        const float width = sprite ? numeric::mul(sprite->w, visual.scaleX()) : 0.0f;
        const float height = sprite ? numeric::mul(sprite->h, visual.scaleY()) : 0.0f;
        const bool outside = numeric::wide(enemy.x) + width <= -192 ||
            numeric::wide(enemy.x) - width >= 192 ||
            numeric::wide(enemy.y) + height <= 0 ||
            numeric::wide(enemy.y) - height >= 448;
        if (outside) {
            if (enemy.entered) enemy.alive = false;
        } else {
            enemy.entered = true;
        }
    }
}

void LevelSimulation::startBulletAnimation(Bullet &bullet, int interrupt)
{
    if (!m_bulletAnimations) return;
    bullet.animation.bindGlobalSeed(&m_seed);
    if (bullet.animation.start(*m_bulletAnimations, bulletScript(bullet.type, bullet.color), 0, 0, 1, true, timeScale)) {
        bullet.animation.interrupt(interrupt);
    }
}

float LevelSimulation::bulletSpriteWidth(const Bullet &bullet) const
{
    const auto *sprite = m_bulletAnimations ? m_bulletAnimations->sprite(bullet.animation.spriteId()) : nullptr;
    return sprite ? sprite->w : 0.0f;
}

void LevelSimulation::startBulletTransform(Bullet &bullet)
{
        // A zero concurrency field waits for all running effects. Timed
        // effects start one per tick; immediate operations can chain.
        for (int budget = 0; budget < 18 && bullet.extension < 18; ++budget) {
            const auto extension = bullet.extensions[bullet.extension];
            if (!extension.flags || (!extension.concurrent && !bullet.active.empty())) break;
            ++bullet.extension;
            if (!(extension.flags & bullet.flags)) continue;
            if (extension.flags == 0x400000) {
                // 0x4062B0 consumes two consecutive extension records to
                // construct the same shot descriptor used by ECL 86..94.
                if (bullet.extension >= 18) {
                    recordFault(vm::Fault::InvalidOperand, 0, 0, extension.flags);
                    break;
                }
                const auto &next = bullet.extensions[bullet.extension++];
                const uint32_t packed = uint32_t(extension.a);
                BulletPattern pattern;
                pattern.x = bullet.x; pattern.y = bullet.y;
                pattern.mode = (packed >> 24) & 0x7f;
                pattern.type = (packed >> 16) & 0xff;
                pattern.color = (packed >> 8) & 0xff;
                pattern.extension = packed & 0xff;
                pattern.count = int16_t(extension.b);
                pattern.layers = int16_t(next.a);
                pattern.speed = extension.x; pattern.speed2 = extension.y;
                pattern.angle = next.x; pattern.spread = next.y;
                pattern.flags = next.b;
                pattern.extensions = bullet.extensions;
                emitPattern(pattern);
                if (packed & 0x80000000u) {
                    // 0x4077A0 enters cancellation, keeping the slot occupied
                    // until ANM interrupt 1 finishes.
                    bullet.cancelling = true;
                    bullet.animation.interrupt(1);
                    bullet.age = 0;
                    return;
                }
                continue;
            }
            if (extension.flags == 0x2000000) {
                if (extension.a < 0 || extension.a >= 18) {
                    recordFault(vm::Fault::InvalidOperand, 0, 0, extension.a);
                    break;
                }
                bullet.extension = extension.a;
                continue;
            }
            if (extension.flags == 0x1000000) {
                bullet.group = extension.a;
                m_bulletSlotGroups[std::size_t(bullet.slot)] = extension.a;
                continue;
            }
            if (extension.flags == 0x10000) {
                bullet.cancelling = true;
                break;
            }
            if (extension.flags == 8192) {
                bullet.grace = float(extension.a);
                continue;
            }
            if (extension.flags == 16384) {
                if (m_bulletAnimations)
                    bullet.animation.start(*m_bulletAnimations, bulletScript(extension.a, extension.b), 0, 0, 1, true, timeScale);
                continue;
            }
            if (extension.flags == 131072) {
                sound(extension.a, bullet.x);
                continue;
            }
            if ((extension.flags == 16 || extension.flags == 32) && bullet.extension > 1)
                sound(bullet.sound);
            if (extension.flags != 1 && extension.flags != 16 && extension.flags != 32 &&
                extension.flags != 64 && extension.flags != 128 && extension.flags != 256 &&
                extension.flags != 1024 && extension.flags != 2048 && extension.flags != 32768 &&
                extension.flags != 0x100000 && extension.flags != 0x200000) {
                recordFault(vm::Fault::MissingService, 101, 0, extension.flags);
                break;
            }
            Bullet::Active active;
            active.effect = extension;
            active.angle = extension.y <= -990 ? bullet.angle : extension.y;
            active.speed = extension.y <= -999 ? bullet.speed : extension.y;
            if (extension.flags == 1024 || extension.flags == 2048)
                active.speed = extension.x < 0 ? bullet.speed : extension.x;
            bullet.active.erase(
                std::remove_if(bullet.active.begin(), bullet.active.end(),
                               [&](const auto &entry) {
                                   return entry.effect.flags == extension.flags;
                               }),
                bullet.active.end());
            bullet.active.push_back(active);
            const auto rank = [](int flags) {
                switch (flags) {
                case 1: return 0; case 16: return 1; case 32: return 2;
                case 64: return 3; case 256: return 4; case 128: return 5;
                case 1024: case 2048: return 6;
                case 0x100000: return 7; case 0x200000: return 8;
                default: return 9;
                }
            };
            std::stable_sort(bullet.active.begin(), bullet.active.end(),
                [&](const auto &a, const auto &b) {return rank(a.effect.flags) < rank(b.effect.flags);});
            break;
        }
}

void LevelSimulation::tickBullet(Bullet &bullet)
{
    bullet.age = numeric::add(bullet.age, timeScale);
    if (bullet.appearing || bullet.cancelling) {
        bullet.x = numeric::add(bullet.x,
                                numeric::mul(numeric::mul(bullet.vx, timeScale), .5f));
        bullet.y = numeric::add(bullet.y,
                                numeric::mul(numeric::mul(bullet.vy, timeScale), .5f));
        if (bullet.appearing)
            bullet.appearing = bullet.animation.alive() && bullet.animation.firstInteger() == 0;
    }
    if (!bullet.appearing && !bullet.cancelling) {
        startBulletTransform(bullet);
        for (auto &active : bullet.active) {
            const auto &effect = active.effect;
            if (effect.flags == 1) active.finished = int(active.time) > 16;
            else if (effect.flags == 32768) active.finished = int(float(effect.a) - active.time) <= 0;
            // 0x40/0x80/0x100 restart their clock at the reset step instead of
            // expiring once the duration elapses, so they never finish on the
            // generic rule (0x407050/0x4072E0/0x4071A0).
            else if (effect.flags != 64 && effect.flags != 128 && effect.flags != 256 &&
                     effect.flags != 1024 && effect.flags != 2048)
                active.finished = uint32_t(int(active.time)) >= uint32_t(effect.a);
            if (active.finished) continue;
            if (effect.flags == 1) {
                const float extra = numeric::narrow(5.0L - 5.0L * active.time / 16.0L);
                const float speed = numeric::add(bullet.speed, extra);
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), speed);
            } else if (effect.flags == 1024 || effect.flags == 2048) {
                // 0x407440 reflects before movement. 0x800 reflects the top
                // and sides; 0x400 also reflects the bottom. The position and
                // stored polar speed are deliberately not corrected.
                if (bullet.x <= -192 || bullet.x >= 192 || bullet.y <= 0 || bullet.y >= 448) {
                    sound(bullet.sound);
                    if (bullet.x < -192 || bullet.x >= 192)
                        bullet.angle = normalizeAngle(numeric::narrow(-numeric::wide(bullet.angle) - 3.14159274f));
                    if (bullet.y < 0 || (bullet.y >= 448 && effect.flags == 1024))
                        bullet.angle = numeric::neg(bullet.angle);
                    bullet.vx = numeric::narrow(numeric::cosExtended(numeric::wide(bullet.angle)) * active.speed);
                    bullet.vy = numeric::narrow(numeric::sinExtended(numeric::wide(bullet.angle)) * active.speed);
                    if (++active.repeats >= effect.a) active.finished = true;
                }
            } else if (effect.flags == 0x100000 || effect.flags == 0x200000) {
                if (effect.flags == 0x100000) {
                    if (bullet.x < -192) bullet.x = numeric::add(bullet.x, 384);
                    else if (bullet.x > 192) bullet.x = numeric::sub(bullet.x, 384);
                } else {
                    if (bullet.y < 0) bullet.y = numeric::add(bullet.y, 448);
                    else if (bullet.y > 448) bullet.y = numeric::sub(bullet.y, 448);
                }
            } else if (effect.flags == 16) {
                bullet.speed = numeric::mulAdd(effect.x, timeScale, bullet.speed);
                bullet.vx = numeric::add(bullet.vx,
                                         numeric::mul(numeric::mul(numeric::cos(active.angle),
                                                                   effect.x), timeScale));
                bullet.vy = numeric::add(bullet.vy,
                                         numeric::mul(numeric::mul(numeric::sin(active.angle),
                                                                   effect.x), timeScale));
                if (std::abs(bullet.vx) > .0001f || std::abs(bullet.vy) > .0001f)
                    bullet.angle = numeric::atan2(bullet.vy, bullet.vx);
            } else if (effect.flags == 32) {
                bullet.speed = numeric::mulAdd(effect.x, timeScale, bullet.speed);
                bullet.angle = normalizeAngle(
                    numeric::add(bullet.angle, numeric::mul(effect.y, timeScale)));
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), bullet.speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), bullet.speed);
            } else if (effect.flags == 64) {
                float speed = bullet.speed;
                if (uint32_t(int(active.time)) < uint32_t(effect.a))
                    speed = numeric::narrow(numeric::wide(bullet.speed) -
                        numeric::wide(active.time) * bullet.speed / effect.a);
                else {
                    sound(bullet.sound);
                    ++active.repeats;
                    bullet.angle = numeric::add(bullet.angle, effect.x);
                    bullet.speed = active.speed;
                    speed = bullet.speed;
                    active.time = 0;
                }
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), speed);
            } else if (effect.flags == 128) {
                // 0x4072E0, the only difference to 0x407050 (flag 0x40) being
                // the reset angle: instead of turning by a fixed delta the
                // bullet is aimed at the player through 0x4303E0 and then
                // rotated by the stored delta. Retail runs this for every
                // bullet whose ECL flags carry 0x80 (op 101 registers the
                // record with flag 128), so a missing branch leaves the whole
                // volley flying straight.
                float speed = bullet.speed;
                if (uint32_t(int(active.time)) < uint32_t(effect.a))
                    speed = numeric::narrow(numeric::wide(bullet.speed) -
                        numeric::wide(active.time) * bullet.speed / effect.a);
                else {
                    sound(bullet.sound);
                    ++active.repeats;
                    const float dx = numeric::sub(playerX, bullet.x);
                    const float dy = numeric::sub(playerY, bullet.y);
                    // 0x4303E0 returns atan2(player-bullet) and falls back to
                    // pi/2 when the two positions coincide.
                    const float aim = (dx == 0 && dy == 0)
                        ? 1.5707964f : numeric::atan2(dy, dx);
                    bullet.angle = normalizeAngle(numeric::add(aim, effect.x));
                    bullet.speed = active.speed;
                    speed = bullet.speed;
                    active.time = 0;
                    if (active.repeats >= effect.b) active.finished = true;
                }
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), speed);
            } else if (effect.flags == 256) {
                // 0x4071A0: same decelerate/reset clock as 0x40, but the reset
                // step sets the angle outright (record[0]) instead of adding it.
                float speed = bullet.speed;
                if (uint32_t(int(active.time)) < uint32_t(effect.a))
                    speed = numeric::narrow(numeric::wide(bullet.speed) -
                        numeric::wide(active.time) * bullet.speed / effect.a);
                else {
                    sound(bullet.sound);
                    ++active.repeats;
                    bullet.angle = effect.x;
                    bullet.speed = active.speed;
                    speed = bullet.speed;
                    active.time = 0;
                    if (active.repeats >= effect.b) active.finished = true;
                }
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), speed);
            }
            active.time = numeric::add(active.time, timeScale > .99f ? 1.0f : timeScale);
        }
        bullet.active.erase(
            std::remove_if(bullet.active.begin(), bullet.active.end(), [](const auto &active) {
                return active.finished || (active.effect.flags == 64 && active.repeats >= active.effect.b);
            }),
            bullet.active.end());
        bullet.x = numeric::add(bullet.x, numeric::mul(bullet.vx, timeScale));
        bullet.y = numeric::add(bullet.y, numeric::mul(bullet.vy, timeScale));
    }
    const auto *sprite = m_bulletAnimations ? m_bulletAnimations->sprite(bullet.animation.spriteId()) : nullptr;
    // 0x405120 tests collision after movement, before bounds and ANM. A hit
    // immediately enters cancellation (state 3 / interrupt 1), and slows the
    // rest of this same bullet-manager pass to half speed.
    if (!dead && !cleared && !invulnerable && frames > 60 &&
        !bullet.appearing && !bullet.cancelling && (bullet.controlFlags & 2) && bullet.grace <= 0) {
        const float reach=numeric::add(m_hit,bullet.radius);
        if (std::fabs(numeric::sub(bullet.x,playerX))<=reach &&
            std::fabs(numeric::sub(bullet.y,playerY))<=reach) {
            hitPlayer({CollisionKind::Bullet,bullet.id,bullet.x,bullet.y});
            bullet.cancelling=true;bullet.appearing=false;bullet.age=0;
            bullet.animation.interrupt(1);
        }
    }
    if (sprite && (bullet.x + sprite->w <= -192 || bullet.x - sprite->w >= 192 ||
                            bullet.y + sprite->h <= 0 || bullet.y - sprite->h >= 448))
        deactivateBullet(bullet);
    if (bullet.alive) {
        bullet.animation.update(timeScale);
        if (m_bulletAnimations && !bullet.animation.alive()) deactivateBullet(bullet);
        bullet.animation.setOffset(320 + bullet.x, 16 + bullet.y);
        bullet.animation.setRotation(bullet.angle + 1.5707963f);
    }
}

} // namespace th95::scene
