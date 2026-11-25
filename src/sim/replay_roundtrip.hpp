#pragma once
#include <filesystem>

namespace th95::sim {
int testReplayRoundtrip(const std::filesystem::path &archive,
                        const std::filesystem::path &output);
}
