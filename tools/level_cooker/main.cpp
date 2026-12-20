// IrrCry Rev. 11 level cooker — .elevel authoring to .elbin cooked binary.
//
//   irrcry-level-cooker cook <in.elevel> <out.elbin> [--lz4|--zstd] [--align 16|32]
//   irrcry-level-cooker inspect <in.elbin>
//   irrcry-level-cooker decompile <in.elbin> <out.elevel>
#include "level/ELevel.h"
#include "level/Elbin.h"
#include "../common/ToolArgs.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace irrcry;

namespace {

[[nodiscard]] std::vector<std::byte> readFile(const fs::path& file, bool& ok) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        std::cerr << "error: cannot open " << irrcry::tools::pathToUtf8(file) << "\n";
        ok = false;
        return {};
    }
    ok = true;
    std::string text{std::istreambuf_iterator<char>(in), {}};
    const auto* begin = reinterpret_cast<const std::byte*>(text.data());
    return {begin, begin + text.size()};
}

[[nodiscard]] bool writeFile(const fs::path& file, std::span<const std::byte> bytes) {
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    if (ec) { std::cerr << "error: cannot create output directory " << irrcry::tools::pathToUtf8(file.parent_path()) << ": " << ec.message() << "\n"; return false; }
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "error: cannot write " << irrcry::tools::pathToUtf8(file) << "\n";
        return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

void printUsage() {
    std::cout <<
        "IrrCry Rev. 11 level cooker\n"
        "  cook <in.elevel> <out.elbin> [--lz4|--zstd] [--align 16|32]  cook the authoring level\n"
        "  inspect <in.elbin>                                           print the chunk directory\n"
        "  decompile <in.elbin> <out.elevel>                            decode back to .elevel\n";
}

} // namespace

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
    if (argc < 3) {
        printUsage();
        return 2;
    }
    const std::string command = argv[1];

    if (command == "cook") {
        if (argc < 4) {
            printUsage();
            return 2;
        }
        level::elbin::CookOptions options;
        for (int i = 4; i < argc; ++i) {
            const std::string flag = argv[i];
            if (flag == "--lz4") options.codec = level::elbin::Codec::Lz4;
            else if (flag == "--zstd") options.codec = level::elbin::Codec::Zstd;
            else if (flag == "--align" && i + 1 < argc) {
                const int alignment = std::stoi(argv[++i]);
                if (alignment != 16 && alignment != 32) {
                    std::cerr << "error: --align must be 16 or 32\n";
                    return 2;
                }
                options.chunkAlignment = static_cast<std::uint32_t>(alignment);
            } else {
                std::cerr << "error: unknown option '" << flag << "'\n";
                return 2;
            }
        }
        if (options.codec != level::elbin::Codec::None && !level::elbin::codecAvailable(options.codec)) {
            std::cerr << "error: requested codec is not available in this build\n";
            return 1;
        }
        level::LevelDocument document;
        std::string error;
        if (!level::loadELevel(irrcry::tools::pathFromUtf8(argv[2]), document, nullptr, &error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        std::vector<std::byte> bytes;
        if (!level::elbin::cook(document, options, bytes, &error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        if (!writeFile(irrcry::tools::pathFromUtf8(argv[3]), bytes)) return 1;
        std::cout << "cooked " << irrcry::tools::pathToUtf8(irrcry::tools::pathFromUtf8(argv[3])) << ": " << document.entities.size() << " entities, "
                  << document.tilemaps.size() << " tilemap(s), " << bytes.size() << " bytes"
                  << " (codec " << (options.codec == level::elbin::Codec::None
                                        ? std::string("none")
                                        : std::string(options.codec == level::elbin::Codec::Lz4 ? "lz4" : "zstd"))
                  << ", align " << options.chunkAlignment << ")\n";
        return 0;
    }

    if (command == "inspect") {
        bool ok = false;
        const auto bytes = readFile(irrcry::tools::pathFromUtf8(argv[2]), ok);
        if (!ok) return 1;
        level::elbin::InspectResult result;
        std::string error;
        if (!level::elbin::inspect(bytes, result, &error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        std::cout << "version " << result.version << " flags " << result.flags
                  << " size " << result.totalSize << " headerCrc " << (result.headerCrcOk ? "ok" : "BAD") << "\n";
        for (const auto& chunk : result.chunks)
            std::cout << "  " << chunk.id << "  offset " << chunk.offset << "  stored " << chunk.storedSize
                      << "  raw " << chunk.rawSize << "  crc32 " << std::hex << chunk.crc32 << std::dec
                      << "  codec " << (chunk.codec == level::elbin::Codec::None
                                            ? "none"
                                            : (chunk.codec == level::elbin::Codec::Lz4 ? "lz4" : "zstd")) << "\n";
        return 0;
    }

    if (command == "decompile") {
        if (argc < 4) {
            printUsage();
            return 2;
        }
        bool ok = false;
        const auto bytes = readFile(irrcry::tools::pathFromUtf8(argv[2]), ok);
        if (!ok) return 1;
        level::LevelDocument document;
        std::string error;
        if (!level::elbin::parse(bytes, document, &error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        if (!level::saveELevel(irrcry::tools::pathFromUtf8(argv[3]), document, &error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        std::cout << "decompiled " << irrcry::tools::pathToUtf8(irrcry::tools::pathFromUtf8(argv[3])) << ": " << document.entities.size() << " entities, "
                  << document.tilemaps.size() << " tilemap(s)\n";
        return 0;
    }

    printUsage();
    return 2;
}
