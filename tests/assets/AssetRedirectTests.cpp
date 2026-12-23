#include "assets/AssetDatabase.h"
#include "assets/AssetRedirects.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

static void writeFile(const fs::path& path, const char* text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    assert(out.good());
}

int main() {
    using namespace irrcry;
    const fs::path root = fs::temp_directory_path() / "irrcry-asset-redirect-tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    writeFile(root / "Content" / "new_mesh.obj", "o mesh\n");

    assets::AssetDatabase database(root);
    assets::AssetDatabaseDiagnostic dbError;
    assert(database.open(&dbError));
    const assetfmt::Guid current("12345678-1111-4111-8111-123456789abc");
    assert(database.registerAsset("Content/new_mesh.obj", assetfmt::AssetType::Mesh, current, &dbError));

    assets::AssetRedirectRegistry redirects;
    std::string error;
    const assetfmt::Guid legacy("aaaaaaaa-1111-4111-8111-123456789abc");
    const assetfmt::Guid older("bbbbbbbb-1111-4111-8111-123456789abc");
    assert(redirects.addGuidRedirect(legacy, current, &error));
    assert(redirects.addGuidRedirect(older, legacy, &error));
    assert(redirects.resolveGuid(older).value() == current);
    assert(!redirects.addGuidRedirect(current, older, &error)); // cycle is rejected, not merely detected at load.

    assert(redirects.addPathRedirect("Content/old_mesh.obj", "Content/new_mesh.obj", &error));
    assert(redirects.addPathRedirect("Content/legacy_mesh.obj", "Content/old_mesh.obj", &error));
    assert(redirects.resolvePath("Content/legacy_mesh.obj").value() == "Content/new_mesh.obj");
    assert(!redirects.addPathRedirect("Content/new_mesh.obj", "Content/legacy_mesh.obj", &error));
    assert(!redirects.addPathRedirect("../outside.obj", "Content/new_mesh.obj", &error));
    assert(!redirects.resolvePath("C:/outside.obj"));

    assets::SoftAssetRef soft{older, "Content/legacy_mesh.obj"};
    const auto resolved = redirects.resolve(soft, database, &error);
    assert(resolved && resolved->guid == current && resolved->relativePath == "Content/new_mesh.obj");
    assets::SoftAssetRef pathOnly{{}, "Content/legacy_mesh.obj"};
    const auto resolvedByPath = redirects.resolve(pathOnly, database, &error);
    assert(resolvedByPath && resolvedByPath->guid == current);

    auto jsonRef = soft.toJson();
    assets::SoftAssetRef roundTrip;
    assert(assets::SoftAssetRef::fromJson(jsonRef, roundTrip, &error));
    assert(roundTrip.guid == older && roundTrip.fallbackPath == soft.fallbackPath);
    assets::SoftAssetRef unchanged{current, "keep.obj"};
    assert(!assets::SoftAssetRef::fromJson(core::json::Value::Object{{"guid", "bad-guid"}}, unchanged, &error));
    assert(unchanged.guid == current && unchanged.fallbackPath == "keep.obj");

    const auto registry = root / ".irrcry" / "AssetRedirects.json";
    assert(redirects.saveAtomic(registry, &error));
    assets::AssetRedirectRegistry loaded;
    assert(loaded.load(registry, &error));
    assert(loaded.guidRedirectCount() == 2 && loaded.pathRedirectCount() == 2);
    assert(loaded.resolve(soft, database, &error));

    auto corrupted = loaded.toJson();
    auto cycle = redirects.toJson();
    auto& guidRows = cycle["guidRedirects"].array();
    core::json::Value::Object badRow;
    badRow.emplace("from", current.toString());
    badRow.emplace("to", older.toString());
    guidRows.emplace_back(std::move(badRow));
    assert(!loaded.fromJson(cycle, &error));
    auto duplicate = redirects.toJson();
    duplicate["guidRedirects"].array().push_back(duplicate["guidRedirects"].array().front());
    assert(!loaded.fromJson(duplicate, &error));
    assert(loaded.resolve(soft, database, &error)); // failed load is transactional.
    (void)corrupted;

    fs::remove_all(root, ec);
    std::cout << "Asset redirect and soft-reference tests: PASS\n";
    return 0;
}
