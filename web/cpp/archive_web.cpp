#include "archive.hpp"
#include "TitleHost.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

th95::Archive archive;
std::string entryName;

}

extern "C" {

int th95_title_start() { return th95::web::startTitle(archive); }

int th95_web_open_archive(const uint8_t *data, std::size_t size)
{
    if (!data || size == 0) {
        archive.close();
        return 0;
    }
    return archive.openBytes(std::vector<uint8_t>(data, data + size), "browser upload") ? 1 : 0;
}

void th95_web_close_archive()
{
    archive.close();
    entryName.clear();
}

std::size_t th95_web_entry_count()
{
    return archive.entries().size();
}

const char *th95_web_entry_name(std::size_t index)
{
    if (index >= archive.entries().size()) {
        entryName.clear();
        return entryName.c_str();
    }
    entryName = archive.entries()[index].name;
    return entryName.c_str();
}

std::uint32_t th95_web_entry_size(std::size_t index)
{
    if (index >= archive.entries().size()) {
        return 0;
    }
    return archive.entries()[index].size;
}

std::uint32_t th95_web_entry_compressed_size(std::size_t index)
{
    if (index >= archive.entries().size()) {
        return 0;
    }
    return archive.entries()[index].compSize;
}

std::size_t th95_web_extract_entry(std::size_t index, std::uint8_t *output,
                                  std::size_t capacity)
{
    if (index >= archive.entries().size() || !output) {
        return 0;
    }
    const auto decoded = archive.extract(archive.entries()[index]);
    if (decoded.size() > capacity) {
        return 0;
    }
    std::copy(decoded.begin(), decoded.end(), output);
    return decoded.size();
}

}
