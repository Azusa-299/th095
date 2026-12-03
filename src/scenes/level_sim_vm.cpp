#include "level_sim.hpp"
#include "bullet_catalog.hpp"
#include "../log.hpp"
#include "../numeric/numeric.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace th95::scene {
// Retail AddNormalizeAngle (0x41B500) folds the value into (-PI, PI] with
// single-precision adds/subtracts, at most 0x21 iterations per side.
float LevelSimulation::normalizeAngle(float angle)
{
    constexpr float pi = 3.14159274f, twoPi = 6.28318548f;
    for (int step = 0; step <= 0x20 && angle > pi; ++step) angle = numeric::sub(angle, twoPi);
    for (int step = 0; step <= 0x20 && angle < -3.14159274f; ++step) angle = numeric::add(angle, twoPi);
    return angle;
}

// Retail's eight-entry interpolator table (0x4A4250) is seven copies of
// 0x4115A0 and one Hermite callback at 0x411600; the frame tail in
// level_sim_actor.cpp runs them.

int LevelSimulation::integerVariable(Enemy &enemy, Thread &thread, int id)
{
    if (id >= 10000 && id <= 10007) return thread.integers[id - 10000];
    if (id >= 10020 && id <= 10023) return thread.counters[id - 10020];
    if (id >= 10036 && id <= 10039) return thread.intArguments[id - 10036];
    if (id >= 10044 && id <= 10047) return m_globalIntegers[id - 10044];
    if (id == 10016) return int(random() & 0x7fffffffu);
    if (id == 10018) return static_cast<int32_t>(random());
    return numeric::truncToInt(variable(enemy, thread, id));
}

float LevelSimulation::variable(Enemy &enemy, Thread &thread, int id)
{
    if (debugRandomDraws() && (id == 10016 || id == 10017 || id == 10018 || id == 10019 || id == 10065))
        std::fprintf(stderr, "ECLRNG frame=%d enemy=%u script=%d op=%d off=%u id=%d seed=%u\n",
                     frames, enemy.id, thread.script, m_debugOpcode, m_debugOffset, id, unsigned(seed()));
    if (id >= 10000 && id <= 10007) return float(thread.integers[id - 10000]);
    if (id >= 10008 && id <= 10015) return thread.floats[id - 10008];
    if (id >= 10020 && id <= 10023) return float(thread.counters[id - 10020]);
    if (id >= 10036 && id <= 10039) return float(thread.intArguments[id - 10036]);
    if (id >= 10040 && id <= 10043) return thread.arguments[id - 10040];
    if (id >= 10044 && id <= 10047) return float(m_globalIntegers[id - 10044]);
    if (id >= 10048 && id <= 10051) return m_globals[id - 10048];
    if (id >= 10077 && id <= 10080) return thread.scratch[id - 10077];
    switch (id) {
    case 10016: return float(random() & 0x7fffffff);
    case 10017: return unit();
    case 10018: return float(random());
    case 10019: return numeric::sub(numeric::mul(unit(), 2.0f), 1.0f);
    case 10026: return enemy.worldX;
    case 10027: return enemy.worldY;
    case 10028: return 0;
    case 10029: return playerX;
    case 10030: return playerY;
    case 10031: return 0;
    case 10032: return numeric::atan2(numeric::sub(playerY, enemy.y), numeric::sub(playerX, enemy.x));
    case 10033: return float(enemy.photoCount);
    case 10034: {
        const auto dx = numeric::wide(playerX) - enemy.worldX;
        const auto dy = numeric::wide(playerY) - enemy.worldY;
        return numeric::narrow(std::sqrt(dx * dx + dy * dy));
    }
    case 10052: return enemy.angle;
    case 10053: return enemy.angularVelocity;
    case 10054: return enemy.speed;
    case 10055: return enemy.acceleration;
    case 10065: return numeric::sub(numeric::mul(numeric::mul(unit(), 2.0f), float(numeric::kPi)),
                                   float(numeric::kPi));
    case 10069: return enemy.vx;
    case 10070: return enemy.vy;
    case 10081: return float(photos);
    case 10082: {
        // Retail reads photoTargets[0]->worldPosition.x; the slot is written by
        // ECL 0x6D (boss registration), so LV3 scripts can orbit the target.
        const Enemy *target = photoTarget(0);
        return target ? target->worldX : 0.0f;
    }
    case 10084: return float(attempts);
    case 10083: {
        const Enemy *target = photoTarget(0);
        return target ? target->worldY : 0.0f;
    }
    case 10085:
        return numeric::atan2(
            numeric::sub(playerY, numeric::add(enemy.y, enemy.shotY)),
            numeric::sub(playerX, numeric::add(enemy.x, enemy.shotX)));
    default:
        recordFault(vm::Fault::UnsupportedVariable, 0, 0, id);
        return 0;
    }
}

void LevelSimulation::assign(Enemy &enemy, Thread &thread, int id, float value, bool integer)
{
    const auto stored = [&]() { return integer ? float(numeric::truncToInt(value)) : value; };
    if (id >= 10000 && id <= 10007) {
        thread.integers[id - 10000] = numeric::truncToInt(value);
        return;
    }
    if (id >= 10008 && id <= 10015) {
        thread.floats[id - 10008] = value;
        return;
    }
    if (id >= 10020 && id <= 10023) {
        thread.counters[id - 10020] = numeric::truncToInt(value);
        return;
    }
    if (id >= 10036 && id <= 10039) {
        thread.intArguments[id - 10036] = numeric::truncToInt(value);
        return;
    }
    if (id >= 10040 && id <= 10043) {
        thread.arguments[id - 10040] = value;
        return;
    }
    if (id >= 10044 && id <= 10047) {
        m_globalIntegers[id - 10044] = numeric::truncToInt(value);
        return;
    }
    if (id >= 10048 && id <= 10051) {
        m_globals[id - 10048] = value;
        return;
    }
    if (id >= 10077 && id <= 10080) {
        thread.scratch[id - 10077] = value;
        return;
    }
    switch (id) {
    case 10026: enemy.x = stored(); break;
    case 10027: enemy.y = stored(); break;
    case 10052: enemy.angle = stored(); break;
    case 10053: enemy.angularVelocity = stored(); break;
    case 10054: enemy.speed = stored(); break;
    case 10055: enemy.acceleration = stored(); break;
    case 10077: enemy.minX = stored(); break;
    case 10078: enemy.minY = stored(); break;
    default: recordFault(vm::Fault::UnsupportedVariable, 0, 0, -id); break;
    }
}

void LevelSimulation::emit(Enemy &enemy, Thread &thread, const format::EclCommand &command)
{
    const auto f = [&](int index) {
        return command.mask & (1u << (index + 1)) ? variable(enemy, thread, int(command.number(index)))
                                                  : command.number(index);
    };
    const auto n = [&](int index) {
        return command.mask & (1u << (index + 1)) ? integerVariable(enemy, thread, command.integer(index))
                                                  : command.integer(index);
    };
    const int rawType = command.integer(0) & 65535;
    const int rawColor = (unsigned(command.integer(0)) >> 16) & 65535;
    const int type = command.mask & 1 ? integerVariable(enemy, thread, rawType) : rawType;
    const int color = command.mask & 2 ? integerVariable(enemy, thread, rawColor) : rawColor;
    const int count = n(1);
    const int layers = n(2);
    const int mode = command.opcode - 86;
    if (type < 0 || type >= 24 || count < 0 || count > kBulletSlots || layers < 0 || layers > kBulletSlots) {
        recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, type);
        return;
    }
    const float angle = f(5);
    const float spread = f(6);
    const float speed = f(3);
    const float speed2 = f(4);
    BulletPattern pattern;
    // 0x412670 uses the world position (+0x28F4/+0x28F8) plus the ECL shot
    // offset. The world snapshot is refreshed before every instruction, so an
    // op 63 clamp earlier in the tick is visible here.
    pattern.x = numeric::add(enemy.worldX, enemy.shotX);
    pattern.y = numeric::add(enemy.worldY, enemy.shotY);
    pattern.type = type; pattern.color = color;
    pattern.count = count; pattern.layers = layers; pattern.mode = mode;
    pattern.angle = angle; pattern.spread = spread;
    pattern.speed = speed; pattern.speed2 = speed2;
    pattern.flags = n(7);
    pattern.extensions = enemy.extensions;
    pattern.shotSound = enemy.shotSound;
    pattern.transformSound = enemy.transformSound;
    emitPattern(pattern);
}

void LevelSimulation::emitPattern(const BulletPattern &pattern)
{
    const auto &[x,y,angle,spread,speed,speed2,type,color,count,layers,mode,
                 flags,extension,shotSound,transformSound,extensions] = pattern;
    if (type < 0 || type >= 24 || count < 0 || count > kBulletSlots ||
        layers < 0 || layers > kBulletSlots || mode < 0 || mode > 8 ||
        extension < 0 || extension >= 18) {
        recordFault(vm::Fault::InvalidOperand, 0, 0, type);
        return;
    }
    const float aim = numeric::atan2(numeric::sub(playerY, y), numeric::sub(playerX, x));
    for (int layer = 0; layer < layers; ++layer)
        for (int index = 0; index < count; ++index) {
            const int slot = allocateBulletSlot();
            if (slot < 0) return;
            float direction = angle;
            float velocity = layers <= 1
                ? speed
                : numeric::sub(speed, numeric::mul(numeric::div(numeric::sub(speed, speed2),
                                                                float(layers)),
                                                   float(layer)));
            if (mode <= 1) {
                float offset = count & 1
                    ? numeric::mul(float((index + 1) / 2), spread)
                    : numeric::add(numeric::mul(float(index / 2), spread),
                                   numeric::mul(spread, .5f));
                if (index & 1) offset = numeric::neg(offset);
                direction = numeric::add(direction, numeric::add(offset, mode == 0 ? aim : 0.0f));
            } else if (mode <= 3) {
                direction = numeric::add(
                    direction,
                    numeric::add(numeric::div(numeric::mul(float(index), 2.0f * float(numeric::kPi)),
                                              float(count)),
                                 numeric::add(numeric::mul(float(layer), spread),
                                              mode == 2 ? aim : 0.0f)));
            } else if (mode <= 5) {
                direction = numeric::add(
                    direction,
                    numeric::add(numeric::div(float(numeric::kPi), float(count)),
                                 numeric::add(numeric::div(numeric::mul(float(index),
                                                                       2.0f * float(numeric::kPi)),
                                                           float(count)),
                                              mode == 4 ? aim : 0.0f)));
            } else if (mode == 6) {
                direction = numeric::add(numeric::mul(unit(), numeric::sub(angle, spread)), spread);
            } else if (mode == 7) {
                direction = numeric::add(
                    direction,
                    numeric::add(numeric::div(numeric::mul(float(index), 2.0f * float(numeric::kPi)),
                                              float(count)),
                                 numeric::mul(float(layer), spread)));
                velocity = numeric::add(numeric::mul(unit(), numeric::sub(speed, speed2)), speed2);
            } else {
                direction = numeric::add(numeric::mul(unit(), numeric::sub(angle, spread)), spread);
                velocity = numeric::add(numeric::mul(unit(), numeric::sub(speed, speed2)), speed2);
            }
            Bullet bullet;
            bullet.id = m_nextId++;
            bullet.slot = slot;
            // +0x330 is left untouched by the spawn routine, so the slot's
            // previous group survives until a 0x1000000 extension overwrites.
            bullet.group = m_bulletSlotGroups[std::size_t(slot)];
            bullet.x = x;
            bullet.y = y;
            bullet.type = type;
            bullet.color = color;
            bullet.angle = normalizeAngle(direction);
            bullet.speed = velocity;
            bullet.radius = numeric::div(bulletRadius(type), 2);
            bullet.flags = flags;
            bullet.extensions = extensions;
            bullet.extension = extension;
            bullet.sound = transformSound;
            // Appearance interrupt 7/8/9 starts four velocity steps behind.
            if (bullet.flags & 14) {
                bullet.x = numeric::sub(bullet.x, numeric::mul(numeric::mul(numeric::cos(direction),
                                                                            velocity), 4.0f));
                bullet.y = numeric::sub(bullet.y, numeric::mul(numeric::mul(numeric::sin(direction),
                                                                            velocity), 4.0f));
            }
            bullet.vx = numeric::mul(numeric::cos(direction), velocity);
            bullet.vy = numeric::mul(numeric::sin(direction), velocity);
            const int interrupt=bullet.flags&2?7:bullet.flags&4?8:bullet.flags&8?9:2;
            bullet.appearing = interrupt != 2;
            startBulletAnimation(bullet, interrupt);
            startBulletTransform(bullet);
            if (m_bulletAnimations) bullet.animation.update(timeScale);
            // tickBullet writes the render position every frame, but it is
            // skipped while the player is locked (spell declaration) and while
            // the shutter freezes the scene. Bullets spawned during either
            // pause must still appear frozen at their spawn point, so write the
            // offset and rotation here as well.
            bullet.animation.setOffset(320 + bullet.x, 16 + bullet.y);
            bullet.animation.setRotation(bullet.angle + 1.5707963f);
            m_bullets.push_back(std::move(bullet));
            if (m_bullets.back().alive) m_bulletBySlot[slot] = &m_bullets.back();
            m_nextBulletSlot = (slot + 1) % kBulletSlots;
            ++emitted;
        }
    if (flags & 512) {
        sound(shotSound, x);
        ++volleyEvent;
        volleyX = x;
        volleyY = y;
    }
}

void LevelSimulation::run(Enemy &enemy, Thread &thread)
{
    if (thread.script < 0) return;
    // The wait countdown and the script clock are separate fields. A tick spent
    // waiting freezes the clock (see below) and costs one step of the countdown.
    bool waited = false;
    const auto body = [&]() {
    for (int budget = 0; budget < 4096; ++budget) {
        // Retail refreshes +10484 from local +10400 at every loop head.
        // Interpolation writes local coordinates but other actors can still
        // observe this pre-movement world sample until the next VM tick.
        enemy.worldX = enemy.x;
        enemy.worldY = enemy.y;
        if (int(thread.wait) > 0) {
            thread.wait = numeric::sub(thread.wait, timeScale);
            // Retail 0x408f8d subtracts one step from the script clock on the
            // tick it spends waiting and the tail adds the same step back, so a
            // waiting tick leaves the clock frozen.
            waited = true;
            return;
        }
        if (thread.script < 0 || thread.script >= int(m_ecl.scripts.size())) {
            recordFault(vm::Fault::MissingResource, 0, 0, thread.script);
            thread.script = -1;
            return;
        }
        const auto &script = m_ecl.scripts[thread.script];
        if (thread.pc >= script.commands.size()) {
            thread.script = -1;
            return;
        }
        const auto &command = script.commands[thread.pc];
        if (command.terminator()) {
            thread.script = -1;
            return;
        }
        if (float(command.time) > numeric::floorValue(thread.time)) break;
        m_debugOpcode = command.opcode;
        m_debugOffset = command.offset;
        ++executed;
        ++thread.pc;
        const auto f = [&](int index) {
            return command.mask & (1u << index) ? variable(enemy, thread, int(command.number(index)))
                                                : command.number(index);
        };
        const auto n = [&](int index) {
            return command.mask & (1u << index) ? integerVariable(enemy, thread, command.integer(index))
                                                : command.integer(index);
        };
        const auto put = [&](float value, bool integer) {
            assign(enemy, thread, integer ? command.integer(0) : int(command.number(0)), value, integer);
        };
        const auto jump = [&](int time, int relative) {
            const int destination = int(command.offset) + relative;
            const auto it = std::find_if(script.commands.begin(), script.commands.end(),
                                         [&](const auto &candidate) {
                                             return int(candidate.offset) == destination;
                                         });
            if (it == script.commands.end()) {
                recordFault(vm::Fault::UnresolvedJump, command.opcode, command.offset, destination);
                return;
            }
            thread.pc = std::size_t(it - script.commands.begin());
            thread.time = float(time);
        };
        switch (command.opcode) {
        case 0: break;
        case 1: enemy.alive = false; thread.script = -1; return;
        case 2:
            // Retail's case 2 falls back to the loop head after storing the
            // timer, so the setting tick already consumes one step of it
            // (0x408E70: LABEL_992 advances the command pointer and loops, the
            // head then sees timer > 0 and subtracts). "wait 2" therefore costs
            // one skipped tick, not two.
            thread.wait = float(n(0));
            break;
        case 4: jump(command.integer(0), command.integer(1)); break;
        case 5: {
            const int id = command.integer(2);
            const int value = numeric::wrapSub(numeric::truncToInt(variable(enemy, thread, id)), 1);
            assign(enemy, thread, id, float(value), true);
            if (value > 0) jump(command.integer(0), command.integer(1));
            break;
        }
        case 6: put(float(n(1)), true); break;
        case 7: put(f(1), false); break;
        case 10:
            put(numeric::add(variable(enemy, thread, command.integer(0)), float(n(1))), true);
            break;
        case 11:
            // 0x40941E: integer in-place SUBTRACT (dest -= operand 1).
            put(float(numeric::wrapSub(
                    numeric::truncToInt(variable(enemy, thread, command.integer(0))), n(1))),
                true);
            break;
        case 14: {
            // 0x40968D: integer in-place MODULO (dest = dest % operand 1, idiv
            // remainder). LV4-4's ecl7_b keeps its volley counter here.
            const int divisor = n(1);
            const int value = numeric::truncToInt(variable(enemy, thread, command.integer(0)));
            put(divisor ? float(value % divisor) : 0.0f, true);
            break;
        }
        case 15:
            put(numeric::add(variable(enemy, thread, int(command.number(0))), f(1)), false);
            break;
        case 16:
            put(numeric::sub(variable(enemy, thread, int(command.number(0))), f(1)), false);
            break;
        case 17:
            put(numeric::mul(variable(enemy, thread, int(command.number(0))), f(1)), false);
            break;
        case 18:
            // Float DIVIDE 0x12; LV3 script 7 uses it to derive a volley wait.
            put(numeric::div(variable(enemy, thread, int(command.number(0))), f(1)), false);
            break;
        // 0x14..0x18 are the two-operand integer forms; 0x15 is SUBTRACT and
        // 0x16 is MULTIPLY in the retail table, which LV1-4 script 4 uses to
        // derive its volley wait from the photo count (12 - 3*photos).
        case 20: put(float(numeric::wrapAdd(n(1), n(2))), true); break;
        case 21: put(float(numeric::wrapSub(n(1), n(2))), true); break;
        case 22: put(float(numeric::wrapMul(n(1), n(2))), true); break;
        case 23: {
            const int value = n(1), divisor = n(2);
            put(divisor ? float(value / divisor) : 0, true);
            break;
        }
        case 24: {
            const int value = n(1), divisor = n(2);
            put(divisor ? float(value % divisor) : 0, true);
            break;
        }
        case 25: put(numeric::add(f(1), f(2)), false); break;
        case 26: put(numeric::sub(f(1), f(2)), false); break;
        case 27: put(numeric::mul(f(1), f(2)), false); break;
        case 28: {
            const float numerator = f(1), denominator = f(2);
            put(denominator ? numeric::div(numerator, denominator) : 0, false);
            break;
        }
        case 30: {
            const int id = command.integer(0);
            assign(enemy, thread, id,
                   numeric::add(variable(enemy, thread, id), 1.0f), true);
            break;
        }
        case 35: {
            // 0x411700: interpolate one variable to a value already known to the
            // script. Retail resolves operand 2 twice (once for the delta, once
            // for the additive term), so a random operand there draws twice.
            const float from = f(1);
            const float delta = numeric::sub(from, f(2));
            const float factor = f(3);
            put(numeric::add(numeric::mul(delta, factor), f(2)), false);
            break;
        }
        case 36: {
            // 0x4117F0: install the first free (or same-target) interpolator
            // slot. Operand 0 is the raw float variable id, 1 the duration,
            // 2 the callback index, 3 the easing mode and 4..7 the parameters.
            const float target = command.number(0);
            for (auto &slot : thread.interpolation) {
                if (slot.active && slot.affectedVariable != target) continue;
                slot.active = true;
                slot.timer = 0;
                slot.affectedVariable = target;
                slot.duration = n(1);
                slot.callbackIndex = n(2);
                slot.easing = n(3);
                for (int index = 0; index < 4; ++index)
                    slot.parameters[index] = command.number(std::size_t(4 + index));
                break;
            }
            break;
        }
        case 37:
            // 0x409F7F: fold a float operand into (-PI, PI] through the retail
            // AddNormalizeAngle helper before storing it.
            put(normalizeAngle(f(0)), false);
            break;
        case 38: {
            // ECL 0x26: polar velocity. arg0/arg1 are the two destination
            // variables, arg2 the angle and arg3 the speed.
            const float angle = normalizeAngle(f(2)), speed = f(3);
            assign(enemy, thread, int(command.number(0)),
                   numeric::mul(numeric::cos(angle), speed), false);
            assign(enemy, thread, int(command.number(1)),
                   numeric::mul(numeric::sin(angle), speed), false);
            break;
        }
        // 0x28..0x33 are the comparison family (0x4215F0). Even opcodes compare
        // integers, odd opcodes floats: ==, !=, <, <=, >, >=.
        case 40: if (n(0) == n(1)) jump(command.integer(2), command.integer(3)); break;
        case 41: if (f(0) == f(1)) jump(command.integer(2), command.integer(3)); break;
        case 42: if (n(0) != n(1)) jump(command.integer(2), command.integer(3)); break;
        case 43: if (f(0) != f(1)) jump(command.integer(2), command.integer(3)); break;
        case 44: if (n(0) < n(1)) jump(command.integer(2), command.integer(3)); break;
        case 45: if (f(0) < f(1)) jump(command.integer(2), command.integer(3)); break;
        case 46: if (n(0) <= n(1)) jump(command.integer(2), command.integer(3)); break;
        case 47: if (f(0) <= f(1)) jump(command.integer(2), command.integer(3)); break;
        case 48: if (n(0) > n(1)) jump(command.integer(2), command.integer(3)); break;
        case 49: if (f(0) > f(1)) jump(command.integer(2), command.integer(3)); break;
        case 50: if (n(0) >= n(1)) jump(command.integer(2), command.integer(3)); break;
        case 51: if (f(0) >= f(1)) jump(command.integer(2), command.integer(3)); break;
        case 52:
            thread.stack.push_back({thread.script, thread.pc, thread.time, thread.integers,
                                    thread.floats, thread.counters, thread.intArguments,
                                    thread.arguments, thread.scratch, thread.interpolation, thread.callback});
            thread.script = n(0);
            thread.pc = 0;
            thread.time = 0;
            thread.intArguments = m_globalIntegers;
            thread.arguments = m_globals;
            break;
        case 53:
            if (thread.stack.empty()) {
                thread.script = -1;
                return;
            } else {
                const auto frame = thread.stack.back();
                thread.stack.pop_back();
                thread.script = frame.script;
                thread.pc = frame.pc;
                thread.time = frame.time;
                thread.integers = frame.integers;
                thread.floats = frame.floats;
                thread.counters = frame.counters;
                thread.intArguments = frame.intArguments;
                thread.arguments = frame.arguments;
                thread.scratch = frame.scratch;
                thread.interpolation = frame.interpolation;
                thread.callback = frame.callback;
            }
            break;
        case 54: setEnemyScript(enemy, 0, n(0)); break;
        case 55: {
            // 0x412190: idle, moving left/right, stopping left/right, photo.
            const int first = n(0);
            for (int slot = 0; slot < 6; ++slot) enemy.directionScripts[slot] = first + slot;
            enemy.lastDirection = -1;
            break;
        }
        case 56:
            for (int slot = 5; slot >= 0; --slot) enemy.directionScripts[slot] = n(slot);
            enemy.lastDirection = -1;
            break;
        case 62: setEnemyScript(enemy, 0, enemy.directionScripts[5]); break;
        case 63:
            enemy.x = f(0);
            enemy.y = f(1);
            enemy.vx = enemy.vy = 0;
            // 0x40A8AB writes the local position and immediately calls
            // 0x416320, which clamps it to the op 75 bounds. Later threads in
            // the same tick therefore see the clamped position (LV7-8 script 7
            // moves the boss to minY and script 8 spawns from the clamped y).
            if (enemy.boundsEnabled) {
                enemy.x = numeric::clamp(enemy.x, enemy.minX, enemy.maxX);
                enemy.y = numeric::clamp(enemy.y, enemy.minY, enemy.maxY);
            }
            break;
        case 64:
            enemy.startX = enemy.worldX;
            enemy.startY = enemy.worldY;
            enemy.deltaX = numeric::sub(f(2), enemy.worldX);
            enemy.deltaY = numeric::sub(f(3), enemy.worldY);
            enemy.moveDuration = float(n(0));
            enemy.moveTime = enemy.moveDuration;
            enemy.ease = n(1);
            enemy.moveMode = 2;
            break;
        case 65:
            // 0x40A980 calls AddNormalizeAngle before storing +0x2900.
            // Long-running ECL loops can supply many turns; each retail
            // subtraction rounds to float32 and affects proximity callbacks.
            enemy.angle = normalizeAngle(f(0));
            enemy.speed = f(1);
            enemy.moveMode = 1;
            enemy.moveDuration = 0;
            break;
        case 66: {
            const float angle = f(2), speed = f(3);
            // 0x411150: a non-positive count skips the interpolation and writes
            // polar motion straight onto the actor (angle +10496, speed +10516,
            // moveMode bit 0x400). No shipped script reaches this, but the
            // branch exists in retail and must not silently diverge.
            if (n(0) <= 0) {
                enemy.angle = angle;
                enemy.speed = speed;
                enemy.moveMode = 1;
                break;
            }
            enemy.startX = enemy.worldX;
            enemy.startY = enemy.worldY;
            enemy.moveDuration = float(n(0));
            enemy.moveTime = enemy.moveDuration;
            enemy.ease = n(1);
            enemy.deltaX = numeric::mul(numeric::narrow(numeric::cosExtended(numeric::wide(angle)) * speed), enemy.moveDuration);
            enemy.deltaY = numeric::mul(numeric::narrow(numeric::sinExtended(numeric::wide(angle)) * speed), enemy.moveDuration);
            enemy.moveMode = 2;
            break;
        }
        case 67: {
            constexpr float pi = float(numeric::kPi), halfPi = float(numeric::kPi / 2);
            // Retail's D3D runtime uses single-precision x87 arithmetic.
            // The divide, multiply and offset each round before the angle is
            // used by a later movement/edge-reflection branch.
            const float randomAngle = numeric::mul(unit(), halfPi);
            float angle = playerX >= enemy.x
                ? numeric::sub(randomAngle, float(numeric::kPi / 4))
                : normalizeAngle(numeric::add(randomAngle, float(numeric::kPi * 3 / 4)));
            if (enemy.x < numeric::add(enemy.minX, 96)) {
                if (angle > halfPi) angle = numeric::sub(pi, angle);
                else if (angle < -halfPi) angle = numeric::sub(-pi, angle);
            }
            if (enemy.x > numeric::sub(enemy.maxX, 96)) {
                if (angle >= 0 && angle < halfPi) angle = numeric::sub(pi, enemy.angle);
                else if (angle <= 0 && angle > -halfPi) angle = numeric::sub(-pi, angle);
            }
            if (numeric::add(enemy.minY, 48) > enemy.y && angle < 0) angle = numeric::neg(angle);
            if (numeric::sub(enemy.maxY, 48) < enemy.y && angle > 0) angle = numeric::neg(angle);
            // 0x412490 mirrors op 66: a non-positive count writes the polar
            // angle/speed instead of interpolating a straight segment.
            if (n(0) <= 0) {
                enemy.angle = angle;
                enemy.speed = f(2);
                enemy.moveMode = 1;
                break;
            }
            enemy.startX = enemy.worldX;
            enemy.startY = enemy.worldY;
            enemy.moveDuration = float(n(0));
            enemy.moveTime = enemy.moveDuration;
            enemy.ease = n(1);
            enemy.deltaX = numeric::mul(numeric::narrow(numeric::cosExtended(numeric::wide(angle)) * f(2)), enemy.moveDuration);
            enemy.deltaY = numeric::mul(numeric::narrow(numeric::sinExtended(numeric::wide(angle)) * f(2)), enemy.moveDuration);
            enemy.moveMode = 2;
            break;
        }
        case 70: enemy.angularVelocity = f(0); enemy.moveMode = 1; break;
        case 71: enemy.acceleration = f(0); enemy.moveMode = 1; break;
        case 75:
            enemy.boundsEnabled = true;
            enemy.minX = f(0);
            enemy.minY = f(1);
            enemy.maxX = f(2);
            enemy.maxY = f(3);
            break;
        case 76: enemy.boundsEnabled = false; break;
        case 77: enemy.hitWidth = f(0); enemy.hitHeight = f(1); break;
        case 80:
        case 81: {
            // Retail 0x50/0x51 poke the enemy flag window directly:
            //   bit0 -> 0x40 (set on 0x51, clear on 0x50)
            //   bit1 -> 0x4  (contact collision)
            //   bit2 -> 0x8  (second default-on flag, meaning unrecovered)
            //   bit3 -> 0x10 (0x51 clears, 0x50 sets: draw/target suppression)
            //   bit4 -> 0x4000000 (0x51 clears, 0x50 sets: slot-free bounds test)
            //   bit5 -> +11256 bit 8 (0x51 clears, 0x50 sets)
            // Previous code treated bit3 as the photo-exclusion flag and bit4 as
            // the draw-disable flag, which made LV1-3's satellite enemies (ECL
            // 0x50 with 11) visible and kept them out of the shutter scan.
            const int flags = n(0);
            const bool set = command.opcode == 81;
            if (flags & 1) enemy.attackable = set;
            if (flags & 2) enemy.collision = set;
            if (flags & 8) enemy.hidden = !set;
            if (flags & 16) enemy.boundsCheck = set;
            break;
        }
        case 83: spawn(n(0), enemy.x, enemy.y, &thread); break;
        case 84:
            if (enemy.spawnGate > 0) {
                const float x = numeric::add(enemy.x, f(1));
                const float y = numeric::add(enemy.y, f(2));
                spawn(n(0), x, y, &thread);
            }
            break;
        case 85:
            for (auto &other : m_enemies)
                if (!other.boss) other.alive = false;
            break;
        case 86: case 87: case 88: case 89: case 90: case 91:
        case 92: case 93: case 94:
            emit(enemy, thread, command);
            break;
        case 100: enemy.shotX = f(0); enemy.shotY = f(1); break;
        case 101: {
            const int slot = n(0);
            if (slot < 0 || slot >= 18) {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
                break;
            }
            enemy.extensions[slot] = {n(1), n(3), n(4), f(5), f(6), n(2)};
            break;
        }
        case 102: cancelBullets(); cancelLasers(); break;
        case 103: enemy.shotSound = n(0); enemy.transformSound = n(1); break;
        case 104: {
            sound(14);
            m_effects.push_back({1000, enemy.x, enemy.y, enemy.id});
            m_effects.push_back({1001, enemy.x, enemy.y, enemy.id});
            // Retail stores the declaration streak handle on the declaring
            // enemy (enemy+19644) and the per-frame enemy update drags the
            // animation toward that enemy, so the ring must keep its owner id.
            m_effects.push_back({210, enemy.x, enemy.y, enemy.id});
            std::string name;
            for (std::size_t i = 0; i < command.args.size() && i < 48; ++i) {
                const unsigned byte = static_cast<unsigned char>(command.args[i]) ^ 0xAAu;
                if (!byte) break;
                name.push_back(char(byte));
            }
            if (!name.empty()) {
                spellName = std::move(name);
                spellActive = true;
                ++spellEvent;
            }
            break;
        }
        case 105:
            m_effects.push_back({1002, enemy.x, enemy.y, enemy.id});
            if (spellActive) {
                spellActive = false;
                ++spellEvent;
            }
            break;
        case 106: sound(n(0), enemy.x); break;
        case 108: {
            const int slot = n(1);
            if (slot >= 0 && slot < 32) {
                enemy.interrupts[slot] = n(0);
            } else {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
            }
            break;
        }
        case 109: {
            // 0x40BCDF: a non-negative operand registers the enemy in that
            // boss/photo-target slot (+0x2BE5 keeps the slot index); a negative
            // operand releases the slot it owns.
            const int slot = n(0);
            if (slot >= 0) {
                if (slot < int(m_photoTargets.size())) {
                    m_photoTargets[std::size_t(slot)] = enemy.id;
                    enemy.photoTargetSlot = slot;
                }
                enemy.boss = true;
            } else {
                if (enemy.photoTargetSlot >= 0 &&
                    enemy.photoTargetSlot < int(m_photoTargets.size()))
                    m_photoTargets[std::size_t(enemy.photoTargetSlot)] = 0;
                enemy.photoTargetSlot = -1;
                enemy.boss = false;
            }
            break;
        }
        case 112: enemy.word10330 = n(0); break;
        case 114: remaining = float(n(0)); break;
        case 115: {
            const int slot = n(0);
            if (slot < 0 || slot >= 10) {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
                break;
            }
            enemy.photoThreshold[slot] = n(1);
            enemy.photoScripts[slot] = n(2);
            break;
        }
        case 117: {
            const int slot = n(0), sub = n(1);
            if (slot < 0 || slot >= 16) {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
                break;
            }
            Thread async;
            if (sub >= 0) {
                async = thread;
                async.script = sub;
                async.pc = 0;
                async.time = 0;
                // Retail memsets the new async thread (0x75 mallocs 0x2538
                // bytes and only then copies the parent's variables), so the
                // child never inherits the parent's wait countdown.
                async.wait = 0;
                async.stack.clear();
                // The interpolator slots belong to the context, and retail
                // memsets the child context before copying the variables.
                async.interpolation = {};
                async.callback = -1;
            }
            enemy.async[slot] = async;
            break;
        }
        case 118:
            switch (n(0)) {
            case 0:
                m_effects.push_back({291, enemy.x, enemy.y, 0, 0, false, seed(), true});
                for (int i = 0; i < 32; ++i) {
                    m_effects.push_back({290, enemy.x, enemy.y, 0, 0, false, seed(), true});
                    // bullet.anm script 290 opens with ANM opcode 40 (variable
                    // 10000 = random % 15) and three random float operands.
                    for (int draw = 0; draw < 4; ++draw) (void)random();
                }
                sound(18);
                timeScale = .25f;
                break;
            case 1:
            {
                std::vector<const Bullet *> ordered;
                for (const auto &bullet : m_bullets)
                    if (bullet.alive && bulletSpriteWidth(bullet) >= 64) ordered.push_back(&bullet);
                std::sort(ordered.begin(), ordered.end(), [](const auto *a, const auto *b) {return a->slot < b->slot;});
                std::vector<std::pair<float,float>> positions;
                for (const auto *bullet : ordered) positions.emplace_back(bullet->x, bullet->y);
                for (const auto &[x,y] : positions) spawn(0, x, y);
                break;
            }
            case 2: case 3: case 4: case 5: case 6: case 7:
            // Every other service index resolves through the retail table
            // 0x4A4270 and installs a per-frame handler; runCallback() holds
            // those handlers (8/9 particle + effect, 10/14/17 beams, 12/13
            // player object labels, 18/19 cutscene lock, 20 aim lock,
            // 21 presentation). Indexes without an implementation stay inert,
            // exactly like a table entry pointing at a bare `retn`.
            case 8: case 9: case 10: case 11: case 12: case 13: case 14:
            case 15: case 16: case 17: case 18: case 19: case 20: case 21:
                runCallback(enemy, thread, command.integer(0));
                break;
            default:
                recordFault(vm::Fault::MissingService, command.opcode, command.offset, n(0));
                break;
            }
            break;
        case 119:
            thread.callback = n(0) < 0 ? -1 : n(0);
            break;
        case 124: enemy.word566 = n(0); break;
        case 132: enemy.renderGroup = n(0); break;
        case 141: requiredPhotos = n(0); break;
        case 142:
            if (!cleared) {
                dead = true;
                failureAge = 30;
            }
            break;
        case 143:
            enemy.spawnCircle = (n(0) & 1) != 0;
            enemy.spawnCircleTimer = float(n(1));
            break;
        case 144:
            enemy.warning = enemy.warningDuration = float(n(0));
            m_effects.push_back({293, enemy.x, enemy.y, enemy.id});
            // The warning ring (bullet.anm 293) draws one random value when the
            // object opens, so the global stream must advance here exactly as it
            // does for the 290 explosion script.
            (void)random();
            sound(45);
            break;
        case 145: spawnStraightLaser(enemy, thread, command, false); break;
        case 146: spawnStraightLaser(enemy, thread, command, true); break;
        case 147: spawnRotatingLaser(enemy, thread, command); break;
        case 149: scoreMultiplier = f(0); break;
        case 150: {
            // ECL 0x96 (0x40EDA0) opens the effect ANM inside the op: the
            // object is created and started right here, so the animation's
            // per-frame draws land before the rest of this tick's opcodes
            // instead of at the end of the update. Two 0x96 per frame on LV7-8
            // therefore consume 28 draws before the following op 27 reads its
            // random operand.
            EffectEvent event{n(0), numeric::add(enemy.x, enemy.shotX),
                              numeric::add(enemy.y, enemy.shotY), 0, 0, true};
            event.seed = seed();
            m_effects.push_back(event);
            if (m_enemyEffectAnimations) {
                format::AnmAnimation animation;
                if (animation.start(*m_enemyEffectAnimations, event.script, 0, 0,
                                    event.seed, true, timeScale))
                    m_seed = animation.randomState();
            }
            break;
        }
        case 151: {
            // 0x40E878: resolve script before slot, then start time zero now.
            const int script = n(1), slot = n(0);
            if (slot < 0 || slot >= int(enemy.independentAnimations.size())) {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
                break;
            }
            if (!m_enemyEffectAnimations) {
                recordFault(vm::Fault::MissingResource, command.opcode, command.offset, script);
                break;
            }
            auto &entry = m_independentAnimations.emplace_back();
            entry.id = m_nextId++;
            entry.animation.bindGlobalSeed(&m_seed);
            if (!entry.animation.start(*m_enemyEffectAnimations, script, 0, 0, 1, true, timeScale))
                recordFault(vm::Fault::MissingResource, command.opcode, command.offset, script);
            entry.animation.setOffset(numeric::add(320, numeric::add(enemy.x, enemy.shotX)),
                                      numeric::add(16, numeric::add(enemy.y, enemy.shotY)));
            enemy.independentAnimations[slot] = entry.id;
            break;
        }
        case 152: {
            const int slot = n(0);
            if (slot < 0 || slot >= int(enemy.independentAnimations.size())) {
                recordFault(vm::Fault::InvalidOperand, command.opcode, command.offset, slot);
                break;
            }
            for (auto &entry : m_independentAnimations)
                if (entry.id == enemy.independentAnimations[slot] && entry.animation.alive()) {
                    entry.animation.interrupt(n(1));
                    break;
                }
            break;
        }
        case 153: spawnMovingLaser(enemy, thread, command); break;
        case 155: spawnAdvancedLaser(enemy, thread, command, 155); break;
        case 157: spawnAdvancedLaser(enemy, thread, command, 157); break;
        default:
            recordFault(vm::Fault::UnsupportedInstruction, command.opcode, command.offset);
            break;
        }
        if (!enemy.alive) return;
        if (budget == 4095) {
            recordFault(vm::Fault::BudgetExhausted, 0, 0);
            return;
        }
    }
    };
    body();
    if (enemy.alive && thread.script >= 0) {
        if (thread.callback >= 0) runCallback(enemy, thread, thread.callback);
        advanceInterpolation(enemy, thread);
    }
    if (!waited) thread.time = numeric::add(thread.time, timeScale);
}

} // namespace th95::scene
