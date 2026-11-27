#pragma once
#include <array>
#include <cmath>
#include <optional>

namespace th95::format {

struct AnmViewport {
    float x = 0, y = 0, width = 640, height = 480;
    float nearPlane = 1, farPlane = 10000;
};

using AnmProjectedQuad = std::array<std::array<float, 2>, 4>;

inline std::optional<AnmProjectedQuad> projectAnmQuad(
    const std::array<float, 3> &position, const std::array<float, 2> &size,
    const std::array<float, 3> &rotation, const std::array<int, 2> &anchor,
    const AnmViewport &viewport = {})
{
    const float left = anchor[0] == 1 ? 0 : anchor[0] == 2 ? -size[0] : -size[0] * .5f;
    const float top = anchor[1] == 1 ? 0 : anchor[1] == 2 ? -size[1] : -size[1] * .5f;
    const float centerX = viewport.x + viewport.width * .5f;
    const float centerY = viewport.y + viewport.height * .5f;
    const float distance = viewport.height * .5f / std::tan(.31415927f * .5f);
    const float cosineX = std::cos(rotation[0]), sineX = std::sin(rotation[0]);
    const float cosineY = std::cos(rotation[1]), sineY = std::sin(rotation[1]);
    const float cosineZ = std::cos(rotation[2]), sineZ = std::sin(rotation[2]);
    AnmProjectedQuad result;
    for (std::size_t index = 0; index < result.size(); ++index) {
        const float localX = left + (index % 2) * size[0];
        const float localY = top + (index / 2) * size[1];
        const float rotatedY = localY * cosineX;
        const float rotatedZ = localY * sineX;
        const float rotatedX = localX * cosineY + rotatedZ * sineY;
        const float depth = distance - position[2] + localX * sineY - rotatedZ * cosineY;
        if (depth < viewport.nearPlane || depth > viewport.farPlane) return std::nullopt;
        const float factor = distance / depth;
        result[index] = {{centerX + (position[0] - centerX + rotatedX * cosineZ - rotatedY * sineZ) * factor,
                          centerY + (position[1] - centerY + rotatedX * sineZ + rotatedY * cosineZ) * factor}};
    }
    return result;
}

}
