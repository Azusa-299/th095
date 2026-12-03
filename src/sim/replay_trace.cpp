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
        << ",\"bulletCount\":" << simulation.bulletCount()
        << ",\"lasers\":" << simulation.lasers().size()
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
    if (const char *range = std::getenv("TH95_REPLAY_ENTITY_TRACE")) {
        int begin = 0, end = 0;
        if (std::sscanf(range, "%d:%d", &begin, &end) == 2 &&
            int(index) >= begin && int(index) <= end) {
            out << ",\"playerSpeedScale\":" << simulation.playerSpeedScale();
            out << ",\"bulletState\":[";
            bool first = true;
            for (const auto &b : simulation.bullets()) {
                if (!first) out << ',';
                first = false;
                out << '[' << b.slot << ',' << b.x << ',' << b.y << ',' << b.vx << ',' << b.vy
                    << ',' << b.angle << ',' << b.speed << ',' << b.type << ',' << b.color
                    << ',' << b.extension << ',' << b.flags << ',' << b.appearing << ','
                    << b.cancelling << ',' << b.animation.scriptId() << ',' << b.animation.spriteId() << ']';
            }
            out << "],\"enemyState\":[";
            first = true;
            for (const auto &e : simulation.enemies()) {
                if (!first) out << ',';
                first = false;
                out << '[' << e.id << ',' << e.x << ',' << e.y << ',' << e.vx << ',' << e.vy
                    << ',' << e.angle << ',' << e.moveMode << ',' << e.moveTime << ','
                    << e.moveDuration << ',' << e.startX << ',' << e.startY << ','
                    << e.deltaX << ',' << e.deltaY << ',' << e.main.script << ',' << e.main.time
                    << ',' << e.slot << ',' << e.boss << ',' << e.photoTargetSlot
                    << ',' << e.main.callback << ",[";
                for (std::size_t thread = 0; thread < e.async.size(); ++thread) {
                    if (thread) out << ',';
                    out << '[' << e.async[thread].script << ',' << e.async[thread].callback << ']';
                }
                out << "]]";
            }
            out << "],\"independentState\":[";
            first = true;
            for (const auto &entry : simulation.independentAnimations()) {
                if (!first) out << ',';
                first = false;
                out << '[' << entry.id << ',' << entry.animation.scriptId() << ','
                    << entry.animation.scriptTime() << ',' << entry.animation.burst().active << ']';
            }
            out << "],\"laserState\":[";
            first = true;
            for (const auto &laser : simulation.lasers()) {
                if (!first) out << ',';
                first = false;
                out << '[' << laser.id << ',' << laser.x << ',' << laser.y << ',' << laser.angle
                    << ',' << laser.length << ',' << laser.maximumLength << ',' << laser.width
                    << ',' << laser.type << ',' << laser.color << ',' << int(laser.state)
                    << ',' << laser.rotating << ',' << laser.erased << ']';
            }
            out << ']';
        }
    }
    // Retail's trace sampling reads photoTargets[0] (+0x26AE00) for the boss
    // field, so the port has to resolve the registered slot rather than the
    // first enemy carrying the boss flag.
    if (const auto *target = simulation.photoTarget(0)) {
        out << ",\"boss\":";
        position(out, target->x, target->y);
    }
    if (shutter) {
        out << ",\"shutter\":{\"success\":" << simulation.photoSuccess
            << ",\"score\":" << simulation.calculatedPhotoScore
            << ",\"savedScore\":" << simulation.lastPhotoScore
            << ",\"targets\":" << simulation.photoTargets
            << ",\"bullets\":" << simulation.photoBullets << ",\"size\":";
        position(out, simulation.photoWidth, simulation.photoHeight);
        out << ",\"distanceMultiplier\":";
        number(out, simulation.photoDistanceMultiplier);
        out << ",\"base\":" << simulation.diagnosticPhotoBase
            << ",\"captured\":" << simulation.diagnosticCapturedEnemies << '}';
    }
    if (collision) {
        const auto &source = simulation.collisionSource();
        out << ",\"collision\":{\"kind\":\""
            << (source.kind == LevelSimulation::CollisionKind::Bullet ? "bullet" :
                source.kind == LevelSimulation::CollisionKind::Laser ? "laser" : "enemy")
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
    vm::sink().reset();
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
        const unsigned previousCollision = simulation.collisionEvent;
        const int previousAttempts = simulation.attempts;
        const auto result = level.update({});
        if (level.replayTicksConsumed() != index + 1) {
            stop = "input_not_consumed";
            stalled = true;
            break;
        }
        // Retail's SHUTTER trace breakpoint only fires inside the real capture
        // routine; the automatic slot-10 discard opens the result page but is
        // not a photograph. attempts advances exactly once per real capture, so
        // use it as the marker instead of the visual shutterEvent counter.
        writeTick(out, index, *input, level, previousAttempts != simulation.attempts,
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
        << ",\"fault\":" << (simulation.fault || vm::sink().count(vm::Fault::MissingResource) != 0)
        << ",\"unsupported\":" << simulation.unsupportedCount() + vm::sink().totalCount() << "}\n";
    out.close();
    if (!out) {
        std::fputs("error: cannot write replay trace\n", stderr);
        return 1;
    }
    if (std::getenv("TH95_DIAG_DEBUG")) {
        for (const auto &entry : simulation.diagnostics())
            std::fprintf(stderr, "DIAG %s opcode=%u offset=%u detail=%d count=%u\n",
                         vm::faultName(entry.kind), entry.opcode, entry.offset, entry.detail,
                         entry.count);
        // The ANM machine reports into the shared sink rather than the level
        // simulation counters, so it has to be dumped separately.
        for (const auto &entry : vm::sink().snapshot())
            std::fprintf(stderr, "ANMDIAG %s opcode=%u offset=%u detail=%d count=%u\n",
                         vm::faultName(entry.kind), entry.opcode, entry.offset, entry.detail,
                         entry.count);
    }
    return simulation.fault || stalled ? 1 : 0;
}

} // namespace th95::sim
