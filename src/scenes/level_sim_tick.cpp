#include <cstdio>
#include "level_sim.hpp"
#include "../formats/anm.hpp"
#include "../numeric/numeric.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace th95::scene {

namespace num = th95::numeric;

namespace {

float floorHundredths(float value)
{
    // Retail stores floor(pos * 100) / 100, not a truncation toward zero.
    const float scaled = num::mul(value, 100.0f);
    if (std::fabs(scaled) >= 8388608.0f) return value;
    return num::div(float(std::floor(double(scaled))), 100.0f);
}

} // namespace

void LevelSimulation::update(const platform::InputState &input)
{
    m_sounds.clear();
    m_effects.clear();
    if (input.pause) {
        paused = !paused;
        sound(32);
        return;
    }
    if (paused || fault) return;
    displayedRemaining = remaining;
    if (dead && failureAge >= 30) return;

    advanceShutterErase();
    advancePhotoResult();
    if (m_successResultReady) return;
    if (m_erasing && m_eraseTicks == 4) m_flashTicks = kShutterFlashDuration;
    // Independent ANMs run at priority 9, before player (10), ECL (12) and
    // bullets (14); objects created by ECL first update on the following tick.
    // Photo-manager case 0x23 (0x42AD60, priority 8) clears the freeze flag
    // before this task on the last held frame. The player has not advanced
    // its camera clock from 36 to 37 yet; ECL sees that advance later below.
    const bool animationsFrozen = shutterFrozen() && m_cameraClock < 36;
    if (!animationsFrozen)
        for (auto &entry : m_independentAnimations)
            if (entry.animation.alive()) entry.animation.update(timeScale);
    m_independentAnimations.erase(std::remove_if(m_independentAnimations.begin(),
        m_independentAnimations.end(), [](const auto &entry) {return !entry.animation.alive();}),
        m_independentAnimations.end());
    if (dead) {
        // 0x42FF60 state 2 keeps the player still while its timer advances at
        // the global half speed. Enemy, bullet, item and level tasks continue.
        failureAge = num::add(failureAge, timeScale);
    } else advancePlayerAndCamera(input);
    // The player consumes the previous enemy callback's scale, then the retail
    // task clears it before priority-12 enemies compute the next value.
    m_playerSpeedScale = 1;
    advanceWorld();
    advanceChargeItems();
    // ECL 0x96 (op 150) opens its effect ANM inline; see level_sim_vm.cpp.
    finishTick();
}

void LevelSimulation::advanceShutterErase()
{
    // The photo manager (0x42AD60 state 2) reaches its erase step three frames
    // after the release; from then on it runs 0x407C90 every frame until the
    // shutter sequence ends. Each erased bullet takes the two global draws of
    // its 288 spark, so this ordering is replay-visible.
    // One tick later every spawned 294 burst executes bullet.anm 294's t=2 opcode
    // batch, which draws seven 32-bit values (two 16-bit rotations each).
    for (auto &pending : m_pendingShutterBursts) {
        if (pending.clock < 2) {
            pending.clock = num::add(pending.clock, timeScale);
            continue;
        }
        pending.event.seed = seed();
        m_effects.push_back(pending.event);
        for (int draw = 0; draw < 14; ++draw) m_seed = num::rotateSeed16(m_seed);
        pending.clock = -1;
    }
    m_pendingShutterBursts.erase(std::remove_if(m_pendingShutterBursts.begin(),
        m_pendingShutterBursts.end(), [](const auto &pending) {return pending.clock < 0;}),
        m_pendingShutterBursts.end());
    if (m_erasing) {
        ++m_eraseTicks;
        // Retail's manager leaves the erase state after two passes (the seed
        // trace shows exactly two draw batches, at release+4 and release+5).
        if (m_eraseTicks == 3) {
            score = std::max(0, numeric::wrapAdd(score, lastPhotoScore));
            highScore = std::max(highScore, score);
        }
        if (m_eraseTicks >= 3 && m_eraseTicks <= 4)
            runShutterErase();
        else if (m_eraseTicks > 4)
            m_erasing = false;
    }
}

void LevelSimulation::advancePhotoResult()
{
    m_flashTicks = std::max(0, m_flashTicks - 1);
    photoResultTicks = std::max(0, photoResultTicks - 1);
    if (cleared) {
        const int phase = int(successAge);
        if (phase == 4) {
            for (auto &enemy : m_enemies) {
                const int exitScript = enemy.interrupts[31];
                enemy.main = Thread{};
                for (auto &thread : enemy.async) thread = Thread{};
                enemy.extensions = {};
                enemy.main.script = exitScript;
            }
            for (auto &enemy : m_enemies)
                if (!enemy.boss) enemy.alive = false;
        } else if (phase == 15) {
            cancelBullets();
            cancelLasers();
        }
        m_successResultReady = phase >= 30;
        successAge = num::add(successAge, timeScale);
        focused = false;
        m_charging = false;
        m_shootWasHeld = false;
        m_chargeHeld = 0;
        m_targetInFrame = false;
    }
}

void LevelSimulation::advancePlayerAndCamera(const platform::InputState &input)
{
    const int frame = frames++;
    // 0x430180 returns before 0x42FF60 while level+252 bit 0x400 is set, so a
    // scripted cutscene freezes position, camera, charge and the aim clock
    // while the enemy and bullet tasks keep running.
    if (m_playerLock) return;
    if (cameraState == 4) {
        if (shutterFrozen()) m_cameraClock = num::add(m_cameraClock, 1.0f);
        return;
    }
    if (frame <= 60) {
        playerY = num::narrow(480.0L - num::f80(frame) * 80.0L / 60.0L);
        if (frame < 60) return;
    }

    const bool shooting = input.shoot || input.shootHeld;
    // 0x42F190 turns the direction bits into one of eight states in a fixed
    // order: up+left, down+left, up+right, down+right, down, up, left, right.
    // Left therefore wins over right and down over up when both are held, and
    // an opposite-direction pair still moves diagonally instead of cancelling.
    const bool up = input.upHeld || input.up;
    const bool down = input.downHeld || input.down;
    const bool left = input.leftHeld || input.left;
    const bool right = input.rightHeld || input.right;
    float dx = 0, dy = 0;
    if (up && left) {
        dx = -1;
        dy = -1;
    } else if (down && left) {
        dx = -1;
        dy = 1;
    } else if (up && right) {
        dx = 1;
        dy = -1;
    } else if (down && right) {
        dx = 1;
        dy = 1;
    } else if (down) {
        dy = 1;
    } else if (up) {
        dy = -1;
    } else if (left) {
        dx = -1;
    } else if (right) {
        dx = 1;
    }
    const auto advanceCameraAge = [&] {
        m_previousCameraAge = int(m_cameraAge);
        m_cameraAge = num::add(m_cameraAge, timeScale >= .99f ? 1.0f : timeScale);
    };
    if (cameraState == 1) {
        if (dx != 0 || dy != 0) {
            const bool diagonal = dx != 0 && dy != 0;
            const float step = diagonal ? 2.3334749f : 3.3f;
            cameraX = num::clamp(num::add(cameraX, num::mul(dx, step)), -184.0f, 184.0f);
            cameraY = num::clamp(num::add(cameraY, num::mul(dy, step)), 32.0f, 436.0f);
        }
        photoWidth = num::mulAdd(charge, 160.0f, 96.0f);
        photoHeight = num::mul(photoWidth, .75f);
        if (shooting) {
            // The aiming timer accumulates scaled ticks; once its integer part
            // reaches four the release charge drains by 1/42 per tick.
            if (int(m_cameraClock) >= 4)
                charge = num::max(0.0f, num::sub(charge, 1.0f / 42.0f));
            if (charge > 0.0001f) {
                    timeScale = charge >= .35f
                    ? .25f
                    : num::add(num::mul(num::div(num::sub(.35f, charge), .35f), .75f), .25f);
                const bool inFrame = targetInFrame();
                if (inFrame && !m_targetInFrame) sound(46);
                m_targetInFrame = inFrame;
                updateAimPose();
                m_cameraClock = num::add(m_cameraClock, timeScale);
            } else {
                // Charge exhausted: retail discards the shutter into slot 10
                // without counting an attempt, restores half a charge and enters
                // the shutter state with an empty record.
                charge = .5f;
                cameraState = 2;
                timeScale = 1;
                m_targetInFrame = false;
                photoSuccess = false;
                photoSelf = false;
                photoTargets = 0;
                photoBullets = 0;
                photoDistanceMultiplier = 1.2f;
                lastPhotoScore = 0;
                ++shutterEvent;
                photoResultTicks = 60;
                sound(44, 0, true);
                m_cameraClock = 1;
                // Retail runs the same result-page hold for an empty record:
                // the player step is pinned for 35 frames and the level, enemy
                // and bullet tasks stay skipped for 36.
                m_shutterHold = 35;
                m_taskFreeze = 36;
            }
        } else {
            // 0x432D10 runs from the level task (priority 11); the photo manager
            // (8) and the camera run before the enemy (12) and bullet (14) tasks,
            // so the capture sees this frame's pre-move bullet positions.
            photograph();
        }
        // Retail's player task keeps running with a zeroed direction while the
        // aim state pans the camera, so the stored coordinates are re-quantised
        // here instead of being left untouched.
        quantizePlayerPosition();
        advanceCameraAge();
        return;
    }

    focused = input.shiftHeld;
    m_shiftReleased = focused ? 0 : m_shiftReleased + 1;

    const bool cameraFrozen = shutterFrozen() && m_shutterHold > 0;
    const bool recoveringCharge = cameraState != 2;
    advanceActivePlayer(dx, dy, shooting);
    if (recoveringCharge) advanceCameraCharge(shooting, input.shoot);
    if (!cameraFrozen) advanceCameraAge();
}

void LevelSimulation::quantizePlayerPosition()
{
    // 0x42F190 applies the step and the two-decimal quantisation on every
    // frame, including the aiming state (where the direction is zeroed) and the
    // shutter hold (where player+10776 scales the step to zero). The float32
    // multiply inside floor() matters: floor(320.36f * 100) / 100 lands on
    // 320.35 while 117.67f * 100 rounds up to 11767, so a stationary frame can
    // still move a coordinate by one hundredth.
    playerX = num::clamp(floorHundredths(playerX), -184.0f, 184.0f);
    playerY = num::clamp(floorHundredths(playerY), 32.0f, 436.0f);
}

void LevelSimulation::advanceActivePlayer(float dx, float dy, bool shooting)
{
    const bool diagonal = dx != 0 && dy != 0;
    // The shutter result holds the aiming clock at 1 for 35 frames: retail's
    // player task is skipped entirely (step scale 0) while the result page is
    // still animating, so player+0x29C4 does not advance either.
    const bool shutterHeld = m_shutterHold > 0;
    {
        if (m_shutterHold > 0) {
            // 0x42F190 multiplies the step by player+10776; retail holds that
            // scale at zero through the shutter result, so a down/up input in
            // the recorded stream moves nothing until frame 35 of the sequence.
            --m_shutterHold;
            quantizePlayerPosition();
        } else {
            // Retail runs the player update in camera states 0, 2 and 3; only
            // the aiming state pins the direction to zero. The runtime speed
            // table stores diagonal values as straight/sqrt(2).
            float speed;
            if (diagonal) speed = focused ? m_slowDiagonal : m_fastDiagonal;
            else speed = focused ? m_slow : m_fast;
            if (focused && shooting) speed = num::mul(speed, .22f);
            playerX = num::add(playerX, num::mul(num::mul(num::mul(dx, speed), m_playerSpeedScale), timeScale));
            playerY = num::add(playerY, num::mul(num::mul(num::mul(dy, speed), m_playerSpeedScale), timeScale));
            quantizePlayerPosition();
            // Retail selects script 1/3 while moving left/right and 2/4 when that
            // direction stops; a neutral idle keeps the current script.
            const int direction = dx < 0 ? -1 : dx > 0 ? 1 : 0;
            if (direction != m_previousHorizontal) {
                if (direction < 0) playerAnimation = 1;
                else if (direction > 0) playerAnimation = 3;
                else playerAnimation = m_previousHorizontal < 0 ? 2 : 4;
                m_previousHorizontal = direction;
            }
        }

        const float elapsed = timeScale >= .99f ? 1.0f : timeScale;
        if (cameraState == 2) {
            // player+0x29C4 is a free-running player timer. gdb on LV6-2 shows
            // it pinned at 1 for the 36-frame result hold, then +1 (or +ts)
            // per frame, the exit to state 3 taken on the tick after it passes
            // 60, and the clock restarted at 0 on that same tick.
            if (m_cameraClock >= 60) {
                cameraState = 3;
                m_cameraClock = 0;
            }
            if (!shutterHeld) m_cameraClock = num::add(m_cameraClock, elapsed);
            if (m_cameraClock >= 57 && playerAnimation == 5)
                playerAnimation = 0;
            return;
        }
        if (cameraState == 3) {
            // State 3 leaves at 20 and, unlike state 2, does not restart the
            // timer: retail's clock reads 21.16 on the first state-0 frame.
            if (m_cameraClock >= 20) cameraState = 0;
            if (!shutterHeld) m_cameraClock = num::add(m_cameraClock, elapsed);
            return;
        }

        float targetX = playerX, targetY = playerY;
        const Enemy *boss = photoTarget(0);
        if (m_charging) {
            targetX = playerX;
            targetY = playerY;
        } else if (!boss) {
            targetY = num::sub(playerY, 64.0f);
        } else {
            // 0x430AB0 case 0 mirrors the retail camera follow. scene+728 is the
            // focus state: 1 while the focus key is held, 2 while it is held
            // together with the shutter. The camera offset is a polar vector
            // from the player toward the boss; in the free state the angle
            // chases the player's real displacement (or the boss when idle).
            if (focused) {
                if (shooting) {
                    m_cameraDistance = 56;
                } else {
                    const float cameraDistance = num::hypot(num::sub(playerX, cameraX),
                                                            num::sub(playerY, cameraY));
                    if (cameraDistance >= 56.0f) {
                        const float bossDistance = num::hypot(num::sub(boss->x, playerX),
                                                              num::sub(boss->y, playerY));
                        if (cameraDistance >= bossDistance) {
                            if (cameraDistance > bossDistance)
                                m_cameraDistance = num::sub(cameraDistance, 2.0f);
                        } else {
                            m_cameraDistance = num::add(cameraDistance, 2.0f);
                        }
                    } else {
                        m_cameraDistance = 56;
                    }
                    if (m_cameraDistance >= 88.0f) m_cameraDistance = 88;
                }
            } else {
                if (m_cameraDistance < 48.0f) {
                    if (m_cameraDistance >= 44.0f)
                        m_cameraDistance = num::add(m_cameraDistance, 1.0f);
                } else {
                    m_cameraDistance = num::sub(m_cameraDistance, 1.0f);
                }
                const float moveX = num::sub(playerX, m_previousPlayerX);
                const float moveY = num::sub(playerY, m_previousPlayerY);
                const float aim = num::add(num::mul(moveY, moveY), num::mul(moveX, moveX)) >= 0.1f
                    ? num::atan2(moveY, moveX)
                    : num::atan2(num::sub(boss->y, playerY), num::sub(boss->x, playerX));
                const float pi = float(num::kPi);
                float turn = num::sub(aim, m_cameraAngle);
                // 0x41B580 normalises repeatedly: the stored following angle
                // can accumulate more than one full turn during a long replay.
                while (turn > pi) turn = num::sub(turn, 2 * pi);
                while (turn < -pi) turn = num::add(turn, 2 * pi);
                m_cameraAngle = num::add(m_cameraAngle, num::mul(turn, .04f));
            }
            float offsetX, offsetY;
            if (focused) {
                offsetX = num::sub(boss->x, playerX);
                offsetY = num::sub(boss->y, playerY);
                num::normalize2(offsetX, offsetY);
                offsetX = num::mul(offsetX, m_cameraDistance);
                offsetY = num::mul(offsetY, m_cameraDistance);
            } else {
                offsetX = num::narrow(num::cosExtended(num::wide(m_cameraAngle)) * m_cameraDistance);
                offsetY = num::narrow(num::sinExtended(num::wide(m_cameraAngle)) * m_cameraDistance);
            }
            targetX = num::add(playerX, offsetX);
            targetY = num::add(playerY, offsetY);
            m_previousPlayerX = playerX;
            m_previousPlayerY = playerY;
        }
        {
            // 0x430AB0 clamps the camera aim to [-176,176] x [16,432] after the
            // follow step; the wider bounds belong to the aiming state (0x4328C0).
            cameraX = num::add(cameraX, num::mul(num::sub(targetX, cameraX), .4f));
            cameraY = num::add(cameraY, num::mul(num::sub(targetY, cameraY), .4f));
            if (focused && !m_charging)
                m_cameraAngle = num::atan2(num::sub(cameraY, playerY), num::sub(cameraX, playerX));
            cameraX = num::clamp(cameraX, -176.0f, 176.0f);
            cameraY = num::clamp(cameraY, 16.0f, 432.0f);
        }
    }
}

void LevelSimulation::advanceCameraCharge(bool shooting, bool shootPressed)
{
    const auto passiveCharge = [&] {
        const float rate = num::narrow((m_chargeClock >= 60
            ? num::wide(.001875f)
            : num::wide(m_chargeClock) / 48000.0L + num::wide(.000625f)) * timeScale);
        charge = num::min(1.0f, num::add(charge, rate));
        m_chargeClock = num::add(m_chargeClock, timeScale >= .99f ? 1.0f : timeScale);
    };
    const bool wasFull = charge >= 1.0f;
    if (m_charging) {
        const int cameraAge = int(m_cameraAge);
        if (m_chargeHeld > 60 || (cameraAge != m_previousCameraAge && cameraAge % 2 == 0)) {
            m_effects.push_back({292, playerX, playerY});
            for (int draw = 0; draw < 8; ++draw) m_seed = num::rotateSeed16(m_seed);
        }
        ++m_chargeHeld;
        if (!focused || !shooting) {
            m_charging = false;
            m_chargeHeld = 0;
            sound(42, 0, true);
        }
    } else if (!wasFull && focused && shooting) {
        if (++m_chargeHeld >= 5) {
            m_charging = true;
            m_chargeClock = 0;
            sound(42);
        }
    } else {
        m_chargeHeld = 0;
    }

    if (m_charging) {
        const float rate = num::narrow((m_chargeHeld >= 70
            ? num::wide(.005f)
            : num::f80(m_chargeHeld) * 3.0L / 56000.0L + num::wide(.00125f)) * timeScale);
        charge = num::add(charge, rate);
        if (charge > 1.0f) {
            charge = 1.0f;
            m_charging = false;
            m_chargeHeld = 0;
            sound(42, 0, true);
        }
    }
    if (!m_charging) passiveCharge();

    if (!wasFull && charge >= 1.0f) sound(43);
    if (cameraState == 0 && charge >= 1.0f && !focused && shooting &&
        (shootPressed || m_shiftReleased > 4)) {
        cameraState = 1;
        photoWidth = 256;
        photoHeight = 192;
        timeScale = .25f;
        m_cameraClock = .25f;
        m_targetInFrame = targetInFrame();
        updateAimPose();
        sound(44);
        if (m_targetInFrame) sound(46);
    }
}

void LevelSimulation::updateAimPose()
{
    float angle = num::add(num::atan2(num::sub(cameraY, playerY),
                                     num::sub(cameraX, playerX)), .3926991f);
    if (angle < 0.0f) angle = num::add(angle, 6.2831855f);
    playerAnimation = 5;
    playerAimSprite = 24 + int(num::div(angle, .7853982f)) % 8;
}

void LevelSimulation::advanceEnemyAnimation(Enemy &enemy)
{
    // 0x416290 advances the enemy's main ANM after ECL and movement.
    if (!m_enemyEffectAnimations) return;
    for (std::size_t slot = 0; slot < enemy.visuals.size(); ++slot) {
        const int script = enemy.visualScripts[slot];
        auto &visual = enemy.visuals[slot];
        if (script < 0) {
            if (enemy.visualScripts[slot] == -1 && visual.alive()) visual = {};
            continue;
        }
        visual.bindGlobalSeed(&m_seed);
        if (script != visual.scriptId()) {
            if (!visual.start(*m_enemyEffectAnimations, script, 0, 0, 1, true, timeScale)) {
                visual = {};
                continue;
            }
        }
        visual.setOffset(320 + enemy.x, 16 + enemy.y);
        visual.update(timeScale);
    }
}

void LevelSimulation::advanceWorld()
{
    const bool frozen = shutterFrozen();
    while (!frozen && m_timeline < m_ecl.timeline.size()) {
        const auto &command = m_ecl.timeline[m_timeline];
        if (m_clock < float(command.time)) break;
        ++m_timeline;
        if (command.opcode > 1) {
            recordFault(vm::Fault::UnsupportedInstruction, command.opcode, command.offset);
            continue;
        }
        spawn(command.integer(0), command.number(0), command.number(1), nullptr);
    }

    // Retail raises level+252 bit 0 on the shutter frame (the trace shows
    // 0x101 right after the release), which makes 0x430180, 0x416290 and
    // 0x4059C0 return before running the level, enemy and bullet tasks. The
    // shutter result page therefore moves nothing: the erased set is exactly the
    // frozen capture set. Only the photo manager (0x42C3E0) keeps running.
    if (!frozen) {
        for (int slot = 0; slot < int(m_enemyBySlot.size()); ++slot) {
            auto *entry = m_enemyBySlot[slot];
            if (!entry || !entry->alive) continue;
            auto &enemy = *entry;
            // The captured non-scripted enemy remains drawable for one enemy
            // tick before the retail slot is released (0x415970).
            if (enemy.retirePhase) {
                if (++enemy.retirePhase > 2) enemy.alive = false;
                continue;
            }
            if (enemy.pendingPhotoScript >= 0) {
                enemy.main = Thread{};
                enemy.main.script = enemy.pendingPhotoScript;
                enemy.pendingPhotoScript = -1;
                for (auto &thread : enemy.async) thread = Thread{};
                enemy.extensions = {};
            }
            if (enemy.spawnCircle) {
                enemy.spawnCircleTimer = num::sub(enemy.spawnCircleTimer, timeScale);
                if (timeScale >= enemy.spawnCircleTimer) {
                    enemy.spawnCircleTimer = 0;
                    enemy.spawnCircle = false;
                }
            }
            run(enemy, enemy.main);
            for (auto &thread : enemy.async)
                if (enemy.alive) run(enemy, thread);
            if (enemy.alive) move(enemy);
            // 0x415970 tests each enemy after its movement, before its ANM
            // and before the bullet-manager task. A hit slows later slots.
            if (enemy.alive && enemy.collision && !invulnerable && !cleared && !dead && frames > 60 &&
                std::fabs(num::sub(enemy.x, playerX)) <= num::add(num::mul(enemy.hitWidth, .5f), m_hit) &&
                std::fabs(num::sub(enemy.y, playerY)) <= num::add(num::mul(enemy.hitHeight, .5f), m_hit))
                hitPlayer({CollisionKind::Enemy, enemy.id, enemy.x, enemy.y});
            advanceEnemyAnimation(enemy);
        }
    }

    // 0x4059C0 keeps running during a scripted cutscene, but the managers it
    // drives still stand still: a gdb dump of LV7-5 shows every live bullet at
    // a fixed position from tick 240 to 246 while level+252 carries 0x500.
    advanceBulletsAndCollisions(frozen || m_playerLock);
}

void LevelSimulation::advanceBulletsAndCollisions(bool shutterFrozen)
{
    if (!shutterFrozen) advanceLasers();
    const bool canCollide = !invulnerable && !cleared && !dead && frames > 60 && !shutterFrozen;
    if (canCollide) {
        for (const auto &laser : m_lasers) {
            if (laserHitsPlayer(laser)) {
                hitPlayer({CollisionKind::Laser, laser.id, laser.x, laser.y});
                break;
            }
        }
    }
    m_bulletCount = 0;
    for (int slot = 0; slot < kBulletSlots; ++slot) {
        auto *entry = m_bulletBySlot[slot];
        if (!entry || !entry->alive) continue;
        auto &bullet = *entry;
        if (!shutterFrozen) tickBullet(bullet);
        // 0x405120 counts only slots already visited. Children allocated in
        // an earlier physical slot become visible to this count next tick.
        if (bullet.alive) ++m_bulletCount;
    }
}

void LevelSimulation::hitPlayer(const CollisionSource &collision)
{
    if (dead || collision.kind == CollisionKind::None) return;
    dead = true;
    m_collisionSource = collision;
    ++collisionEvent;
    collisionSeed = seed();
    collisionAnimationScale = timeScale;
    timeScale = .5f;
    failureAge = 0;
    collisionX = playerX;
    collisionY = playerY;
    sound(4);
    // 0x4306D0: 32 script-290 VMs, four uint32 draws each. The new
    // time scale takes effect before the hit bullet's ANM and later slots.
    for (int i = 0; i < 128; ++i) (void)random();
}

void LevelSimulation::finishTick()
{
    // The effect manager runs after the level tasks, so the particle trail of
    // ECL 0x76 service 9 draws at the very end of the frame. 0x4374B0 returns
    // early while level+0xFC carries any of the bits 0/1/2/4/5/6 (the shutter
    // and result pages), which keeps the effect frozen together with the rest
    // of the world instead of consuming draws it never made. Otherwise
    // 0x41B8A0 advances the clock by timeScale (a full step above 0.99) and the
    // particle is spawned while int(elapsed) is below the lifetime.
    if (m_particleTrailTotal > 0 && !shutterFrozen()) {
        m_particleTrailElapsed += timeScale > .99f ? 1.0f : timeScale;
        if (int(m_particleTrailElapsed) < m_particleTrailTotal) {
            // Two 32-bit draws per particle (0x41B470 runs the 16-bit rotation
            // twice), so four seed rotations.
            (void)random();
            (void)random();
        } else {
            m_particleTrailTotal = 0;
        }
    }
    m_bullets.erase(std::remove_if(m_bullets.begin(), m_bullets.end(),
                                   [](const auto &bullet) { return !bullet.alive; }),
                    m_bullets.end());
    m_bulletBySlot = {};
    for (auto &bullet : m_bullets) m_bulletBySlot[bullet.slot] = &bullet;
    m_enemies.erase(std::remove_if(m_enemies.begin(), m_enemies.end(),
                                   [](const auto &enemy) { return !enemy.alive; }),
                    m_enemies.end());
    std::sort(m_enemies.begin(), m_enemies.end(), [](const auto &a, const auto &b) {return a.slot < b.slot;});
    m_enemyBySlot = {};
    for (auto &enemy : m_enemies) m_enemyBySlot[enemy.slot] = &enemy;

    if (!dead || failureAge < 30) {
        if (remaining > 0) {
            const float previous = remaining;
            remaining = num::max(0.0f, num::sub(remaining, timeScale));
            if (int(previous) / 60 != int(remaining) / 60 && int(remaining) <= 659)
                sound(int(remaining) <= 359 ? 36 : 27);
            if (remaining <= 0) {
                dead = true;
                failureAge = 30;
            }
        }
    }
    if (dead || cleared) {
        focused = false;
        m_charging = false;
        sound(42, 0, true);
        sound(44, 0, true);
    }
    if (!shutterFrozen()) m_clock = num::add(m_clock, timeScale);
    if (m_taskFreeze > 0) --m_taskFreeze;
}

bool LevelSimulation::aimBoxHasBoss() const
{
    // 0x4339F0 returns the number of boss slots whose box overlaps the aim
    // box: the centre is the camera, the half extents are half of the live
    // photo width/height (player+0x2A0C/+0x2A10), and the boss carries an
    // extra four-pixel half margin. 0x414580 only tests the result against
    // zero, so an oversized box makes the boss lunge when retail would not.
    for (const auto &enemy : m_enemies) {
        if (!enemy.alive || !enemy.boss || enemy.hidden || enemy.spawnCircle) continue;
        if (std::fabs(enemy.x) > 192.0f || enemy.y < 0.0f || enemy.y > 448.0f) continue;
        if (std::fabs(num::sub(enemy.x, cameraX)) + 4 <= num::mul(photoWidth, .5f) &&
            std::fabs(num::sub(enemy.y, cameraY)) + 4 <= num::mul(photoHeight, .5f))
            return true;
    }
    return false;
}

bool LevelSimulation::targetInFrame() const
{
    // Retail 0x4339F0 scans the boss slot table with a fixed four-pixel half
    // box; the aiming reticle warns about a registered, visible, non-declaring
    // boss, not about the satellite enemies.
    for (const auto &enemy : m_enemies) {
        if (!enemy.alive || !enemy.boss || enemy.hidden || enemy.spawnCircle) continue;
        if (std::fabs(enemy.x) > 192.0f || enemy.y < 0.0f || enemy.y > 448.0f) continue;
        if (std::fabs(num::sub(enemy.x, cameraX)) + 4 <= photoWidth * .5f &&
            std::fabs(num::sub(enemy.y, cameraY)) + 4 <= photoHeight * .5f)
            return true;
    }
    return false;
}

} // namespace th95::scene
