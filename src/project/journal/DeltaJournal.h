#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace irrcry::project::journal {

enum class DeltaKind : std::uint16_t { Property=1, Transform=2, GraphNode=3, Layer=4, DeleteEntity=5, PrefabBatch=6, Custom=255 };
struct DeltaRecord {
    std::uint64_t sequence{};
    std::uint64_t entityId{};
    DeltaKind kind{DeltaKind::Property};
    std::string key;
    std::vector<std::byte> payload;
};
struct ReplayResult {
    std::vector<DeltaRecord> records;
    std::uint64_t lastSequence{};
    std::uintmax_t validBytes{};
    bool ignoredCorruptTail{};
};

/** CRC32-framed append-only project delta journal. A torn final frame is ignored during recovery. */
class DeltaJournal final {
public:
    explicit DeltaJournal(std::filesystem::path path);
    bool append(DeltaRecord record, std::uint64_t* sequence=nullptr, std::string* error=nullptr);
    [[nodiscard]] ReplayResult replay(std::uint64_t afterSequence=0, std::string* error=nullptr) const;
    bool reset(std::uint64_t baseSequence=0, std::string* error=nullptr);
    void setSequenceBase(std::uint64_t baseSequence) noexcept;
    [[nodiscard]] std::uint64_t lastSequence() const noexcept;
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
private:
    std::filesystem::path path_;
    mutable std::mutex mutex_;
    std::uint64_t nextSequence_{};
    std::uint64_t sequenceBase_{};
    bool sequenceInitialized_{};
};

std::uint32_t crc32(const std::byte* data, std::size_t size) noexcept;

} // namespace irrcry::project::journal
