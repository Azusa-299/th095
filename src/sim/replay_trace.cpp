#include "replay_trace.hpp"

#include "../scenes/level.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>

namespace th95::sim {
namespace {

using scene::LevelScene;
using scene::LevelSimulation;

void number(std::ostream &out, float value)
{
    if (std::isfinite(value)) out << value;
    else out << "null";
}

void position(std::ostream &out, float horizontal, float vertical)
{
    out << '[';
    number(out, horizontal);
    out << ',';
    number(out, vertical);
    out << ']';
}

void writeTick(std::ostream &out, std::size_t index, const format::ReplayTick &input,
               const LevelScene &level, bool shutter, bool collision, bool includeItems)
{
    const auto &simulation = level.simulation();
    out << "{\"type\":\"tick\",\"tick\":" << index
        << ",\"simulationFrame\":" << simulation.frames
        << ",\"input\":{\"held\":" << input.held << ",\"pressed\":" << input.pressed
        << ",\"released\":" << input.released << "}"
        << ",\"seed\":" << simulation.seed() << ",\"player\":";
    position(out, simulation.playerX, simulation.playerY);
    out << ",\"camera\":";
    position(out, simulation.cameraX, simulation.cameraY);
    out << ",\"cameraState\":" << simulation.cameraState << ",\"charge\":";
    number(out, simulation.charge);
    out << ",\"timeScale\":";
    number(out, simulation.timeScale);
    out << ",\"remaining\":";
    number(out, simulation.remaining);
    out << ",\"enemyCount\":" << simulation.enemies().size()
        << ",\"bulletCount\":" << simulation.bullets().size()
        << ",\"shutterFlashAlpha\":" << simulation.shutterFlashAlpha()
        << ",\"score\":" << simulation.score
        << ",\"photos\":" << simulation.photos << ",\"requiredPhotos\":" << simulation.requiredPhotos
        << ",\"attempts\":" << simulation.attempts
        << ",\"outcomeReady\":" << simulation.outcomeReady();
    const auto &mask = level.aimOutside();
    if ((simulation.cameraState == 1 || shutter) && mask[1].alive() && mask[2].alive()) {
        out << ",\"aimMaskUv\":[";
        position(out, mask[1].scrollU(), mask[1].scrollV());
        out << ',';
        position(out, mask[2].scrollU(), mask[2].scrollV());
        out << ']';
    }
    bool exitVisuals=false;
    for(const auto &event : simulation.effects()) {
        if(!event.initializedDuringUpdate) continue;
        out << (exitVisuals ? "," : ",\"exitVisualSeeds\":[") << event.seed;
        exitVisuals=true;
    }
    if(exitVisuals) out << ']';
    bool shutterBursts=false;
    for(const auto &event : simulation.effects()) {
        if(!event.shutterBurst) continue;
        out << (shutterBursts ? "," : ",\"shutterBursts\":[") << '[' << event.seed << ',' << event.color << ']';
        shutterBursts=true;
    }
    if(shutterBursts) out << ']';
    if (includeItems) {
        bool first = true;
        out << ",\"chargeItems\":[";
        const auto &items = simulation.chargeItems();
        for (std::size_t slot = 0; slot < items.size(); ++slot) {
            const auto &item = items[slot];
            if (!item.id) continue;
            if (!first) out << ',';
            first = false;
            out << '[' << slot << ',' << item.x << ',' << item.y << ',' << item.vx << ',' << item.vy
                << ',' << item.age << ',' << item.speed << ']';
        }
        out << ']';
    }
    for (const auto &enemy : simulation.enemies()) {
        if (!enemy.alive || !enemy.boss) continue;
        out << ",\"boss\":";
        position(out, enemy.x, enemy.y);
        break;
    }
    if (shutter) {
        out << ",\"shutter\":{\"success\":" << simulation.photoSuccess
            << ",\"score\":" << simulation.lastPhotoScore
            << ",\"targets\":" << simulation.photoTargets
            << ",\"bullets\":" << simulation.photoBullets << ",\"size\":";
        position(out, simulation.photoWidth, simulation.photoHeight);
        out << ",\"distanceMultiplier\":";
        number(out, simulation.photoDistanceMultiplier);
        out << '}';
    }
    if (collision) {
        const auto &source = simulation.collisionSource();
        out << ",\"collision\":{\"kind\":\""
            << (source.kind == LevelSimulation::CollisionKind::Bullet ? "bullet" : "enemy")
            << "\",\"id\":" << source.id << ",\"position\":";
        position(out, source.x, source.y);
        out << '}';
    }
    out << "}\n";
}

bool aliasesInput(const std::filesystem::path &output, const std::filesystem::path &input)
{
    std::error_code error;
    return std::filesystem::equivalent(output, input, error);
}

} // namespace

int traceReplay(const std::filesystem::path &archivePath,
                const std::filesystem::path &replayPath,
                const std::filesystem::path &outputPath)
{
    if (aliasesInput(outputPath, archivePath) || aliasesInput(outputPath, replayPath)) {
        std::fputs("error: trace output must be separate from the replay and archive\n", stderr);
        return 1;
    }
    Archive archive;
    LevelScene level;
    if (!archive.open(archivePath) ||
        !level.load(archive, nullptr, 0, nullptr, nullptr, replayPath) || !level.playback()) {
        std::fputs("error: cannot load replay scene\n", stderr);
        return 1;
    }
    const auto &replay = *level.playback();
    if (replay.tickCount() == 0 || replay.input.size() % 6 != 0) {
        std::fputs("error: replay has no complete input stream\n", stderr);
        return 1;
    }
    std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::fputs("error: cannot open trace output\n", stderr);
        return 1;
    }
    out.imbue(std::locale::classic());
    out << std::boolalpha << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "{\"type\":\"header\",\"version\":1,\"mission\":" << level.mission()
        << ",\"seed\":" << replay.header.seed << ",\"inputTicks\":" << replay.tickCount()
        << ",\"recordedScore\":" << replay.header.score << "}\n";

    const auto &simulation = level.simulation();
    const bool includeItems = std::getenv("TH95_REPLAY_ITEM_TRACE") != nullptr;
    const char *stop = "input_exhausted";
    bool stalled = false;
    for (std::size_t index = 0; index < replay.tickCount() && out; ++index) {
        const auto input = replay.tickAt(index);
        const unsigned previousShutter = simulation.shutterEvent;
        const unsigned previousCollision = simulation.collisionEvent;
        const auto result = level.update({});
        if (level.replayTicksConsumed() != index + 1) {
            stop = "input_not_consumed";
            stalled = true;
            break;
        }
        writeTick(out, index, *input, level, previousShutter != simulation.shutterEvent,
                  previousCollision != simulation.collisionEvent, includeItems);
        if (simulation.fault) {
            stop = "simulation_fault";
            break;
        }
        if (simulation.outcomeReady() && index + 1 < replay.tickCount()) {
            stop = "outcome";
            break;
        }
        if (result != LevelScene::Result::Running) {
            stop = "scene_exit";
            break;
        }
    }
    out << "{\"type\":\"summary\",\"stop\":\"" << stop
        << "\",\"consumedTicks\":" << level.replayTicksConsumed()
        << ",\"score\":" << simulation.score << ",\"photos\":" << simulation.photos
        << ",\"requiredPhotos\":" << simulation.requiredPhotos
        << ",\"cleared\":" << simulation.cleared << ",\"dead\":" << simulation.dead
        << ",\"fault\":" << simulation.fault
        << ",\"unsupported\":" << simulation.unsupportedCount() << "}\n";
    out.close();
    if (!out) {
        std::fputs("error: cannot write replay trace\n", stderr);
        return 1;
    }
    return simulation.fault || stalled ? 1 : 0;
}

} // namespace th95::sim
