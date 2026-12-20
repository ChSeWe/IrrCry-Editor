#pragma once
#include "project/journal/DeltaJournal.h"
#include <filesystem>
#include <string>
#include <vector>
namespace irrcry::project::journal {
struct Snapshot { std::uint64_t lastSequence{}; std::vector<DeltaRecord> records; };
class BinarySnapshot final {
public:
    static bool writeAtomic(const std::filesystem::path& path,const Snapshot& snapshot,std::string* error=nullptr);
    static bool read(const std::filesystem::path& path,Snapshot& snapshot,std::string* error=nullptr);
};
}
