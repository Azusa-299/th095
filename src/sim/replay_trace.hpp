#pragma once

#include <filesystem>

namespace th95::sim {

int traceReplay(const std::filesystem::path &archivePath,
                const std::filesystem::path &replayPath,
                const std::filesystem::path &outputPath);

} // namespace th95::sim
