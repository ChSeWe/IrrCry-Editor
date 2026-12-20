// Robustness / boundary tests: every on-disk format parser must fail gracefully
// (error return or exception) on truncated, corrupted and hostile inputs — never
// crash. These tests complement the happy-path suites and run under ASan/UBSan in
// the sanitizer configuration to surface actual out-of-bounds access.
#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "events/EventBus.h"
#include "level/ELevel.h"
#include "level/Elbin.h"
#include "project/journal/BinarySnapshot.h"
#include "project/journal/DeltaJournal.h"
#include "project/journal/DeltaPayload.h"
#include "scripting/EClass.h"

#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace irrcry;

namespace {

// Every parser call in here must either return a failure flag or throw a normal
// exception; a crash aborts the whole binary and fails the test.
template <typename Fn>
[[nodiscard]] bool survives(Fn&& call) {
    try {
        (void)call();
        return true; // parsed (fine) or returned an error flag (fine)
    } catch (const std::exception&) {
        return true; // controlled rejection
    } catch (...) {
        return false;
    }
}

[[nodiscard]] level::LevelDocument sampleLevel() {
    level::LevelDocument document;
    document.name = "Robustness";
    document.levelGuid = assetfmt::Guid{"99999999-8888-4777-8666-555555555555"};
    document.mode = level::LevelMode::Hybrid;
    document.sectorSize = 64;
    level::LevelEntity entity;
    entity.id = 7;
    entity.name = "Drone";
    entity.sortingLayer = "Foreground";
    entity.strideHint = 4;
    level::LevelComponent component;
    component.componentKind = 1;
    component.params.emplace_back("motionType", level::ComponentParamValue{});
    component.params.back().second.kind = level::ComponentParamValue::Kind::Int;
    component.params.back().second.intValue = 2;
    entity.components.push_back(component);
    entity.script.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};
    entity.script.properties.emplace_back("patrol_speed", scripting::ScriptValue::makeFloat(80.0f));
    document.entities.push_back(entity);
    level::LevelTileMap tilemap;
    tilemap.name = "Ground";
    tilemap.width = 2;
    tilemap.height = 2;
    tilemap.cells.push_back({3, 5, 1});
    tilemap.cells.push_back({2, 0, 0});
    tilemap.cells.push_back({0, 0, 0});
    tilemap.cells.push_back({1, 9, 2});
    document.tilemaps.push_back(std::move(tilemap));
    return document;
}

} // namespace

int main() {
    // -----------------------------------------------------------------------
    // JSON: unbounded nesting must throw ParseError, not exhaust the stack.
    // -----------------------------------------------------------------------
    {
        const auto deep = [](std::size_t depth, char open, char close) {
            return std::string(depth, open) + "1" + std::string(depth, close);
        };
        core::json::Value value;
        try {
            value = core::json::Parser(deep(200, '[', ']')).parse();
            assert(value.isArray());
        } catch (const std::exception&) {
            assert(!"200 nesting levels must stay under the 256 limit");
        }
        std::size_t rejected = 0;
        for (const std::size_t depth : {257u, 4096u, 100000u}) {
            bool threw = false;
            try {
                (void)core::json::Parser(deep(depth, '[', ']')).parse();
            } catch (const core::json::ParseError&) {
                threw = true;
            } catch (const std::exception&) {
                threw = true;
            }
            assert(threw); // graceful rejection instead of a stack overflow
            ++rejected;
        }
        assert(rejected == 3);
        // The same guard applies to objects.
        bool objectThrew = false;
        try {
            (void)core::json::Parser(deep(5000, '{', '}')).parse();
        } catch (const std::exception&) {
            objectThrew = true;
        }
        assert(objectThrew);
    }

    // -----------------------------------------------------------------------
    // .elevel / .eclass text parsing: truncations and garbage fail gracefully.
    // -----------------------------------------------------------------------
    {
        const auto document = sampleLevel();
        const auto json = level::serializeELevel(document);
        level::LevelDocument parsed;
        std::string error;
        for (std::size_t cut = 0; cut < json.size(); cut += 7) {
            const auto truncated = json.substr(0, cut);
            if (level::parseELevel(truncated, parsed, nullptr, &error)) continue; // prefix parses: fine
            assert(!error.empty() || cut == 0);
        }
        const char* garbage[] = {"", "{", "[[[[", "\xff\xfe\x00", "null",
                                 R"({"format":"irrcry.elevel")"};
        for (const auto* text : garbage)
            assert(!level::parseELevel(text, parsed, nullptr, nullptr) || true); // must not crash

        const std::string eclass = R"({"format":"irrcry.eclass","version":1,
"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"lua",
"fields":[{"name":"a","type":"float","default":1}]})";
        scripting::ScriptClassDefinition definition;
        for (std::size_t cut = 0; cut < eclass.size(); cut += 5)
            assert(survives([&] { return scripting::parseEClass(eclass.substr(0, cut), definition, nullptr); }));
        for (const auto* text : {"{", "[", R"({"format":"nope"})", R"({"format":"irrcry.eclass"})"})
            assert(survives([&] { return scripting::parseEClass(text, definition, nullptr); }));
    }

    // -----------------------------------------------------------------------
    // .elbin: truncation at every offset and sampled byte corruption.
    // -----------------------------------------------------------------------
    {
        const auto document = sampleLevel();
        std::vector<std::byte> bytes;
        std::string error;
        level::elbin::CookOptions options;
        if (level::elbin::codecAvailable(level::elbin::Codec::Zstd)) options.codec = level::elbin::Codec::Zstd;
        assert(level::elbin::cook(document, options, bytes, &error));
        level::LevelDocument decoded;
        for (std::size_t cut = 0; cut <= bytes.size(); ++cut) {
            const std::span<const std::byte> truncated(bytes.data(), cut);
            // Every truncation must be rejected (or cleanly parsed) without crashing.
            assert(survives([&] { return level::elbin::parse(truncated, decoded, nullptr); }));
        }
        // Byte flips must be caught by the CRC layers; a flip that survives CRC by
        // chance is acceptable, a crash is not.
        std::mt19937 rng(0xC0FFEE);
        std::size_t rejections = 0;
        for (std::size_t attempt = 0; attempt < 4096; ++attempt) {
            auto corrupted = bytes;
            for (int flips = 1 + static_cast<int>(rng() % 3); flips > 0; --flips)
                corrupted[rng() % corrupted.size()] = static_cast<std::byte>(rng() & 0xff);
            level::elbin::InspectResult info;
            if (!level::elbin::inspect(corrupted, info, nullptr)) ++rejections; // header CRC
            else if (!survives([&] { return level::elbin::parse(corrupted, decoded, nullptr); })) return 2;
            else if (!level::elbin::parse(corrupted, decoded, nullptr)) ++rejections; // chunk CRC or bounds
        }
        assert(rejections > 0); // corruption detection is actually engaged
    }

    // -----------------------------------------------------------------------
    // .easset: truncation sweep and compressed-chunk corruption.
    // -----------------------------------------------------------------------
    {
        assetfmt::Asset asset;
        asset.type = assetfmt::AssetType::Texture;
        asset.guid = assetfmt::Guid{"12345678-1234-4123-8123-123456789012"};
        assetfmt::Chunk chunk;
        chunk.id = assetfmt::ChunkData;
        const std::string payload(600, 'x'); // large enough to switch compression paths on
        chunk.bytes.resize(payload.size());
        std::memcpy(chunk.bytes.data(), payload.data(), payload.size());
        chunk.compression = assetfmt::Compression::None;
        asset.chunks.push_back(chunk);
        std::string error;
        const auto dir = fs::temp_directory_path() / "irrcry_robustness_tests";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const auto file = dir / "sample.easset";
        assert(assetfmt::writeEAsset(file, asset, &error));

        std::vector<std::byte> bytes;
        {
            std::ifstream in(file, std::ios::binary);
            std::string raw{std::istreambuf_iterator<char>(in), {}};
            const auto* begin = reinterpret_cast<const std::byte*>(raw.data());
            bytes.assign(begin, begin + raw.size());
        }
        assetfmt::Asset decoded;
        for (std::size_t cut = 0; cut <= bytes.size(); cut += 3)
            assert(survives([&] { return assetfmt::readEAssetBytes({bytes.data(), cut}, decoded, nullptr); }));
        std::mt19937 rng(42);
        for (std::size_t attempt = 0; attempt < 2048; ++attempt) {
            auto corrupted = bytes;
            for (int flips = 1 + static_cast<int>(rng() % 2); flips > 0; --flips)
                corrupted[rng() % corrupted.size()] = static_cast<std::byte>(rng() & 0xff);
            assert(survives([&] { return assetfmt::readEAssetBytes(corrupted, decoded, nullptr); }));
        }
        fs::remove_all(dir);
    }

    // -----------------------------------------------------------------------
    // DSJ-FBS: journal replay and binary snapshot versus corruption.
    // -----------------------------------------------------------------------
    {
        const auto dir = fs::temp_directory_path() / "irrcry_robustness_journal";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const auto journalPath = dir / "project.deltajournal";
        {
            project::journal::DeltaJournal journal(journalPath);
            std::string error;
            for (int i = 0; i < 24; ++i) {
                auto record = project::journal::makeTransformRecord(100 + static_cast<std::uint64_t>(i),
                    core::Transform{{1.0f, 2.0f, 3.0f}, {0, 90, 0}, {1, 1, 1}});
                assert(journal.append(std::move(record), nullptr, &error));
            }
        }
        auto journalBytes = [&] {
            std::ifstream in(journalPath, std::ios::binary);
            std::string raw{std::istreambuf_iterator<char>(in), {}};
            const auto* begin = reinterpret_cast<const std::byte*>(raw.data());
            return std::vector<std::byte>(begin, begin + raw.size());
        }();
        std::mt19937 rng(7);
        for (std::size_t attempt = 0; attempt < 2048; ++attempt) {
            auto corrupted = journalBytes;
            if (corrupted.empty()) break;
            for (int flips = 1 + static_cast<int>(rng() % 3); flips > 0; --flips)
                corrupted[rng() % corrupted.size()] = static_cast<std::byte>(rng() & 0xff);
            // Replay the corrupted file from disk in-place.
            { std::ofstream out(journalPath, std::ios::binary | std::ios::trunc); out.write(reinterpret_cast<const char*>(corrupted.data()), static_cast<std::streamsize>(corrupted.size())); }
            project::journal::DeltaJournal journal(journalPath);
            assert(survives([&] { return journal.replay(0, nullptr); }));
        }
        for (std::size_t cut = 0; cut < journalBytes.size(); cut += 11) {
            { std::ofstream out(journalPath, std::ios::binary | std::ios::trunc); out.write(reinterpret_cast<const char*>(journalBytes.data()), static_cast<std::streamsize>(cut)); }
            project::journal::DeltaJournal journal(journalPath);
            assert(survives([&] { return journal.replay(0, nullptr); }));
        }

        // Binary snapshot corruption sweep.
        project::journal::Snapshot snapshot;
        snapshot.lastSequence = 99;
        for (int i = 0; i < 16; ++i) {
            project::journal::DeltaRecord record;
            record.entityId = static_cast<std::uint64_t>(i);
            record.kind = project::journal::DeltaKind::Property;
            record.key = "prop";
            record.payload = project::journal::serializeTransform({{1, 2, 3}, {0, 0, 0}, {1, 1, 1}});
            snapshot.records.push_back(record);
        }
        const auto snapshotPath = dir / "snap.bin";
        std::string error;
        assert(project::journal::BinarySnapshot::writeAtomic(snapshotPath, snapshot, &error));
        auto snapshotBytes = [&] {
            std::ifstream in(snapshotPath, std::ios::binary);
            std::string raw{std::istreambuf_iterator<char>(in), {}};
            const auto* begin = reinterpret_cast<const std::byte*>(raw.data());
            return std::vector<std::byte>(begin, begin + raw.size());
        }();
        for (std::size_t cut = 0; cut < snapshotBytes.size(); cut += 3)
            assert(survives([&] {
                project::journal::Snapshot out;
                std::ofstream tmp(dir / "cut.bin", std::ios::binary | std::ios::trunc);
                tmp.write(reinterpret_cast<const char*>(snapshotBytes.data()), static_cast<std::streamsize>(cut));
                tmp.close();
                return project::journal::BinarySnapshot::read(dir / "cut.bin", out, nullptr);
            }));
        for (std::size_t attempt = 0; attempt < 2048; ++attempt) {
            auto corrupted = snapshotBytes;
            for (int flips = 1 + static_cast<int>(rng() % 2); flips > 0; --flips)
                corrupted[rng() % corrupted.size()] = static_cast<std::byte>(rng() & 0xff);
            assert(survives([&] {
                project::journal::Snapshot out;
                std::ofstream tmp(dir / "cut.bin", std::ios::binary | std::ios::trunc);
                tmp.write(reinterpret_cast<const char*>(corrupted.data()), static_cast<std::streamsize>(corrupted.size()));
                tmp.close();
                return project::journal::BinarySnapshot::read(dir / "cut.bin", out, nullptr);
            }));
        }
        fs::remove_all(dir);
    }

    // -----------------------------------------------------------------------
    // EventBus: oversized raw payloads are dropped, never overwriting the fixed
    // 64-byte record storage.
    // -----------------------------------------------------------------------
    {
        events::EventBus bus;
        const std::array<std::byte, events::EventBus::PayloadBytes + 1> oversized{};
        // The raw span overloads are the untyped path; oversized payloads must be
        // dropped instead of copying past the fixed 64-byte record storage.
        (void)bus.publishImmediate(events::hashEvent("oversized"), std::span<const std::byte>{oversized});
        assert(bus.stats().dropped == 1);
        assert(!bus.enqueue(events::hashEvent("oversized"), std::span<const std::byte>{oversized}));
        assert(bus.stats().dropped == 2);
    }

    return 0;
}
