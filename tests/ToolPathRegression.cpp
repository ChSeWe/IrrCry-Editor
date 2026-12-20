#include "tools/common/ToolArgs.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments args(argc, argv);
    assert(args.argc() == argc);
    assert(args.values().size() == static_cast<std::size_t>(argc));

    const std::string folderUtf8 = "IrrCry Export & Tools \xC3\xBC \xCE\xB1";
    const std::string fileUtf8 = "Path Test \xC3\xA4.txt";
    const auto root = std::filesystem::temp_directory_path() / irrcry::tools::pathFromUtf8(folderUtf8);
    const auto target = root / irrcry::tools::pathFromUtf8(fileUtf8);

    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    irrcry::tools::createParentDirectories(target);
    {
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        assert(out.good());
        out << "unicode path ok\n";
        assert(out.good());
    }
    assert(std::filesystem::is_regular_file(target));
    assert(irrcry::tools::pathFromUtf8(irrcry::tools::pathToUtf8(target)) == target);
    assert(irrcry::tools::genericPathToUtf8(target.filename()) == fileUtf8);
    std::ifstream in(target, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    assert(text == "unicode path ok\n");
    std::filesystem::remove_all(root, ec);
    return 0;
}
