#include "replay_roundtrip.hpp"
#include "replay_trace.hpp"
#include "../archive.hpp"
#include "../scenes/level.hpp"
#include "../vm_diagnostics.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace th95::sim {
namespace {
void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

// Hash values explicitly; never hash padding, pointers or object storage.
uint64_t stateHash(const scene::LevelSimulation &s)
{
    uint64_t h = 14695981039346656037ull;
    const auto word = [&](uint32_t v) {
        for (int b = 0; b < 4; ++b) { h ^= uint8_t(v >> (8*b)); h *= 1099511628211ull; }
    };
    const auto real = [&](float v) { uint32_t bits; std::memcpy(&bits, &v, 4); word(bits); };
    word(s.seed()); word(s.frames); word(s.cameraState); word(s.score);
    word(s.photos); word(s.attempts); word(s.dead); word(s.cleared); word(s.outcomeReady());
    word(s.shutterEvent); word(s.collisionEvent); word(s.photoTargets); word(s.photoBullets);
    real(s.playerX); real(s.playerY); real(s.cameraX); real(s.cameraY); real(s.charge);
    real(s.timeScale); real(s.remaining); real(s.failureAge); real(s.successAge);
    const auto thread = [&](const scene::LevelSimulation::Thread &t) {
        word(t.script); word(uint32_t(t.pc)); real(t.time); real(t.wait); word(t.callback);
        for (auto v : t.integers) word(v);
        for (auto v : t.floats) real(v);
    };
    word(uint32_t(s.enemies().size()));
    for (const auto &e : s.enemies()) {
        word(e.id); word(e.slot); real(e.x); real(e.y); real(e.vx); real(e.vy);
        real(e.angle); real(e.moveTime); real(e.moveDuration); thread(e.main);
        for (const auto &t : e.async) thread(t);
    }
    word(uint32_t(s.bullets().size()));
    for (const auto &b : s.bullets()) {
        word(b.id); word(b.slot); real(b.x); real(b.y); real(b.vx); real(b.vy);
        real(b.angle); real(b.speed); real(b.age); word(b.type); word(b.color);
        word(b.extension); word(b.flags); word(b.appearing); word(b.cancelling);
    }
    for (const auto &l : s.lasers()) {
        word(l.id); real(l.x); real(l.y); real(l.angle); real(l.timer);
        real(l.width); real(l.length); word(l.state);
    }
    for (const auto &a : s.independentAnimations()) {
        word(a.id); word(a.animation.scriptId()); real(a.animation.scriptTime());
        word(a.animation.burst().active);
    }
    return h;
}

platform::InputState inputFor(uint16_t held, uint16_t previous)
{
    platform::InputState in;
    const auto pressed = uint16_t(held & ~previous);
    in.rawButtonsValid = true; in.rawButtons = held;
    in.shiftHeld = (held & 1) != 0; in.shootHeld = (held & 2) != 0;
    in.shoot = (pressed & 2) != 0;
    in.upHeld = (held & 0x10) != 0; in.downHeld = (held & 0x20) != 0;
    in.leftHeld = (held & 0x40) != 0; in.rightHeld = (held & 0x80) != 0;
    in.showRate = (pressed & 0x400) != 0; in.lockBest = (pressed & 0x8000) != 0;
    return in;
}

void runOne(Archive &archive, const std::filesystem::path &archivePath,
            const std::filesystem::path &directory, int mission)
{
    std::filesystem::create_directories(directory);
    format::GameConfig config; config.reset(); config.setSeVolume(37);
    format::ScoreProfile profile; profile.setReplayName("ALIGN");
    scene::LevelScene live;
    require(live.load(archive, nullptr, mission, nullptr, &profile, {}, directory, &config),
            "live scene load failed");
    require(live.recording() && live.recording()->header.timestamp == 0, "premature result stamp");
    std::vector<uint64_t> states;
    std::vector<format::ReplayTick> inputs;
    uint16_t previous = 0;
    for (int tick = 0; tick < 12000; ++tick) {
        // Exercise both focus encodings, shooting edges, held auxiliary keys
        // and movement, then let an unmodified simulation reach its result.
        uint16_t held = tick < 40 ? 5 : tick < 50 ? 1 : tick < 60 ? 7 :
            tick < 70 ? 2 : tick < 80 ? 0x8400 : tick < 90 ? 0x40 : tick < 100 ? 0x80 : 0;
        live.recordFrame(1.0/60);
        require(live.update(inputFor(held, previous)) == scene::LevelScene::Result::Running,
                "live update stopped");
        inputs.push_back({held, uint16_t(held & ~previous), uint16_t(previous & ~held)});
        previous = held;
        states.push_back(stateHash(live.simulation()));
        require(!live.simulation().fault, "live simulation fault");
        if (live.recording()->header.timestamp) break;
    }
    require(live.simulation().outcomeReady(), "recording never reached a result");
    const auto recorded = *live.recording();
    require(recorded.tickCount() == inputs.size(), "recorded tick count mismatch");
    require(recorded.header.config == config.bytes(), "config snapshot mismatch");
    require(recorded.header.inputLength == inputs.size()*6, "input length not stamped at result");
    require(recorded.header.trailerLength == (inputs.size()+29)/30, "FPS trailer length mismatch");
    require(std::all_of(recorded.trailer.begin(), recorded.trailer.end(), [](auto v) { return v == 60; }),
            "unexpected FPS sample");
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto got = recorded.tickAt(i);
        require(got && got->held == inputs[i].held && got->pressed == inputs[i].pressed &&
                got->released == inputs[i].released, "recorded input word mismatch");
    }
    // Drive the real result -> save list -> name -> numbered slot path.
    for (int i = 0; i < 12; ++i) live.update({});
    platform::InputState down; down.down = true;
    if (live.simulation().cleared) live.update(down); // success starts on row 2
    else { live.update(down); live.update(down); } // failure starts on row 0
    platform::InputState confirm; confirm.confirm = true;
    live.update(confirm);
    for (int i = 0; i < 8; ++i) live.update({});
    live.update(confirm); live.update(confirm);
    const auto path = directory / "replay/th95_01.rpy";
    format::Replay saved;
    require(format::readReplay(path, saved), "save-menu output cannot be decoded");
    require(saved.input == recorded.input && saved.trailer == recorded.trailer, "save changed input/trailer");
    require(saved.header.timestamp == recorded.header.timestamp && saved.header.score == recorded.header.score,
            "save changed result stamp");
    require(saved.header.name == "ALIGN   " && saved.header.config == config.bytes(), "saved header mismatch");
    const auto slots = format::scanReplays(directory);
    require(slots[0].exists && slots[0].header.sceneId == mission, "saved slot not found by rescan");
    // Overwrite the same slot through the UI and verify its result stamp again.
    live.update(confirm); live.update(confirm);
    require(format::readReplay(path, saved) && saved.input == recorded.input &&
            saved.header.timestamp == recorded.header.timestamp, "slot overwrite mismatch");
    const auto profileBefore = profile.serialize();
    scene::LevelScene playback;
    require(playback.load(archive, nullptr, 0, nullptr, &profile, path, directory), "saved replay load failed");
    require(playback.mission() == mission && playback.playback()->header.seed == recorded.header.seed,
            "scene/seed not restored");
    std::ofstream report(directory / "roundtrip.jsonl");
    for (std::size_t tick = 0; tick < states.size(); ++tick) {
        require(playback.update({}) == scene::LevelScene::Result::Running, "saved replay stopped early");
        const auto hash = stateHash(playback.simulation());
        report << "{\"tick\":" << tick << ",\"recorded\":\"" << states[tick]
               << "\",\"reloaded\":\"" << hash << "\"}\n";
        require(playback.replayTicksConsumed() == tick+1 && hash == states[tick], "reloaded state diverged");
    }
    for (int i = 0; i < 60; ++i) playback.update({});
    require(profile.serialize() == profileBefore, "playback modified score profile");
    require(traceReplay(archivePath, path, directory / "trace.jsonl") == 0, "saved replay trace failed");
    std::printf("roundtrip LV%d-%d: %zu ticks; save/rescan/overwrite/reload/state pass\n",
                mission/10+1, mission%10+1, states.size());
}
}

int testReplayRoundtrip(const std::filesystem::path &archivePath, const std::filesystem::path &output)
{
    try {
        Archive archive; require(archive.open(archivePath), "archive load failed");
        vm::sink().reset();
        for (int mission : {0, 10, 20, 30}) {
            runOne(archive, archivePath, output / ("lv"+std::to_string(mission/10+1)), mission);
        }
        require(vm::sink().totalCount() == 0, "roundtrip has unsupported VM operations");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "roundtrip FAILED: %s\n", error.what());
        return 1;
    }
}
}
