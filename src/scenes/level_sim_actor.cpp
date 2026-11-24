#include "level_sim.hpp"
#include "bullet_catalog.hpp"
#include "../numeric/numeric.hpp"
#include <algorithm>
#include <cmath>

namespace th95::scene {
namespace {

float easing(float x, int mode)
{
    x = numeric::clamp(x, 0.0f, 1.0f);
    if (mode >= 1 && mode <= 3) return numeric::pow(x, float(mode + 1));
    if (mode >= 4 && mode <= 6) return numeric::sub(1.0f, numeric::pow(numeric::sub(1.0f, x),
                                                                      float(mode - 2)));
    return x;
}

} // namespace

void LevelSimulation::advanceEnemyPolarVelocity(Enemy &enemy)
{
    enemy.angle = numeric::wrapAngle(
        numeric::add(enemy.angle, numeric::mul(enemy.angularVelocity, timeScale)));
    enemy.speed = numeric::add(enemy.speed, numeric::mul(enemy.acceleration, timeScale));
}

void LevelSimulation::move(Enemy &enemy)
{
    const float oldX = enemy.x, oldY = enemy.y;
    if (enemy.moveMode == 1) {
        advanceEnemyPolarVelocity(enemy);
        enemy.x = numeric::add(enemy.x,
                               numeric::mul(numeric::mul(numeric::cos(enemy.angle), enemy.speed),
                                            timeScale));
        enemy.y = numeric::add(enemy.y,
                               numeric::mul(numeric::mul(numeric::sin(enemy.angle), enemy.speed),
                                            timeScale));
    }
    if (enemy.moveMode == 2) {
        enemy.moveTime = numeric::add(enemy.moveTime, timeScale);
        const float progress = easing(enemy.moveDuration > 0
                                          ? numeric::div(enemy.moveTime, enemy.moveDuration)
                                          : 1.0f,
                                      enemy.ease);
        const float targetX = numeric::add(enemy.startX, numeric::mul(enemy.deltaX, progress));
        const float targetY = numeric::add(enemy.startY, numeric::mul(enemy.deltaY, progress));
        const float velocityX = numeric::sub(targetX, enemy.x);
        const float velocityY = numeric::sub(targetY, enemy.y);
        enemy.angle = numeric::atan2(velocityY, velocityX);
        if (enemy.moveTime >= enemy.moveDuration) {
            enemy.x = targetX;
            enemy.y = targetY;
            enemy.moveMode = 0;
        } else {
            enemy.x = numeric::mulAdd(velocityX, timeScale, enemy.x);
            enemy.y = numeric::mulAdd(velocityY, timeScale, enemy.y);
        }
    }
    if (enemy.boundsEnabled) {
        enemy.x = numeric::clamp(enemy.x, enemy.minX, enemy.maxX);
        enemy.y = numeric::clamp(enemy.y, enemy.minY, enemy.maxY);
    }
    enemy.vx = numeric::sub(enemy.x, oldX);
    enemy.vy = numeric::sub(enemy.y, oldY);
    if (enemy.boss) {
        const int direction = enemy.vx < -.01f ? 1 : enemy.vx > .01f ? 2 : 0;
        if (direction != enemy.lastDirection) {
            enemy.animation = direction == 1 ? 5 : direction == 2 ? 6
                : enemy.lastDirection == 1 ? 3 : enemy.lastDirection == 2 ? 4 : 2;
            enemy.lastDirection = direction;
        }
    }
    enemy.cooldown = numeric::max(0.0f, numeric::sub(enemy.cooldown, timeScale));
    enemy.warning = numeric::max(0.0f, numeric::sub(enemy.warning, timeScale));
    if (enemy.x > -220 && enemy.x < 220 && enemy.y > -32 && enemy.y < 480) enemy.entered = true;
    // Retail only runs this "left the field, free the slot" test while the
    // enemy's +11252 bit 0x4000000 is clear, which ECL 0x51 bit 4 enables.
    // Satellite enemies (LV1-3 scripts 5/6) set it so they disappear once they
    // fly out; the boss keeps the check disabled.
    if (enemy.boundsCheck && !enemy.boss && enemy.entered &&
        (enemy.x < -256 || enemy.x > 256 || enemy.y < -80 || enemy.y > 528))
        enemy.alive = false;
}

void LevelSimulation::startBulletAnimation(Bullet &bullet, int interrupt)
{
    if (!m_bulletAnimations) return;
    if (bullet.animation.start(*m_bulletAnimations, bulletScript(bullet.type, bullet.color))) {
        bullet.animation.interrupt(interrupt);
        bullet.animation.update(timeScale);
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
            if (extension.flags == 8192) {
                bullet.grace = float(extension.a);
                continue;
            }
            if (extension.flags == 16384) {
                if (m_bulletAnimations)
                    bullet.animation.start(*m_bulletAnimations, bulletScript(extension.a, extension.b));
                continue;
            }
            if (extension.flags == 131072) {
                sound(extension.a, bullet.x);
                continue;
            }
            if ((extension.flags == 16 || extension.flags == 32) && bullet.extension > 1)
                sound(bullet.sound);
            Bullet::Active active;
            active.effect = extension;
            active.angle = extension.y <= -990 ? bullet.angle : extension.y;
            active.speed = extension.y <= -999 ? bullet.speed : extension.y;
            bullet.active.erase(
                std::remove_if(bullet.active.begin(), bullet.active.end(),
                               [&](const auto &entry) {
                                   return entry.effect.flags == extension.flags;
                               }),
                bullet.active.end());
            bullet.active.push_back(active);
            break;
        }
}

void LevelSimulation::tickBullet(Bullet &bullet)
{
    bullet.age = numeric::add(bullet.age, timeScale);
    if (bullet.appearing) {
        bullet.x = numeric::add(bullet.x,
                                numeric::mul(numeric::mul(bullet.vx, timeScale), .5f));
        bullet.y = numeric::add(bullet.y,
                                numeric::mul(numeric::mul(bullet.vy, timeScale), .5f));
        bullet.appearing = bullet.animation.alive() && bullet.animation.firstInteger() == 0;
    }
    if (!bullet.appearing) {
        startBulletTransform(bullet);
        for (auto &active : bullet.active) {
            const auto &effect = active.effect;
            if (effect.flags == 1) active.finished = int(active.time) > 16;
            else if (effect.flags == 32768) active.finished = int(float(effect.a) - active.time) <= 0;
            else if (effect.flags != 64) active.finished = active.time >= effect.a;
            if (active.finished) continue;
            if (effect.flags == 1) {
                const float speed = numeric::sub(
                    numeric::add(bullet.speed, 5.0f),
                    numeric::div(numeric::mul(5.0f, float(int(active.time))), 16.0f));
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), speed);
            } else if (effect.flags == 16 && active.time < effect.a) {
                bullet.speed = numeric::add(bullet.speed, numeric::mul(effect.x, timeScale));
                bullet.vx = numeric::add(bullet.vx,
                                         numeric::mul(numeric::mul(numeric::cos(active.angle),
                                                                   effect.x), timeScale));
                bullet.vy = numeric::add(bullet.vy,
                                         numeric::mul(numeric::mul(numeric::sin(active.angle),
                                                                   effect.x), timeScale));
                if (std::abs(bullet.vx) > .0001f || std::abs(bullet.vy) > .0001f)
                    bullet.angle = numeric::atan2(bullet.vy, bullet.vx);
            } else if (effect.flags == 32 && active.time < effect.a) {
                bullet.speed = numeric::add(bullet.speed, numeric::mul(effect.x, timeScale));
                bullet.angle = numeric::wrapAngle(
                    numeric::add(bullet.angle, numeric::mul(effect.y, timeScale)));
                bullet.vx = numeric::mul(numeric::cos(bullet.angle), bullet.speed);
                bullet.vy = numeric::mul(numeric::sin(bullet.angle), bullet.speed);
            } else if (effect.flags == 64) {
                float speed = bullet.speed;
                if (active.time < effect.a)
                    speed = numeric::sub(speed,
                                         numeric::div(numeric::mul(active.time, bullet.speed),
                                                      float(std::max(1, effect.a))));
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
    if (sprite && (bullet.x + sprite->w <= -192 || bullet.x - sprite->w >= 192 ||
                            bullet.y + sprite->h <= 0 || bullet.y - sprite->h >= 448))
        deactivateBullet(bullet);
    if (bullet.alive) {
        bullet.animation.update(timeScale);
        bullet.animation.setOffset(320 + bullet.x, 16 + bullet.y);
        bullet.animation.setRotation(bullet.angle + 1.5707963f);
    }
}

} // namespace th95::scene
