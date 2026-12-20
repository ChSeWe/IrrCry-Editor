#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "../common/ToolArgs.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
namespace fs=std::filesystem;
static std::string readText(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open "+irrcry::tools::pathToUtf8(p));return{std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char**argv){try{irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv(); fs::path manifest,package;bool smoke=false;for(int i=1;i<argc;++i){std::string a=argv[i];if(a=="--manifest"&&i+1<argc)manifest=irrcry::tools::pathFromUtf8(argv[++i]);else if(a=="--package"&&i+1<argc)package=irrcry::tools::pathFromUtf8(argv[++i]);else if(a=="--smoke-test")smoke=true;else if(a=="--help"){std::cout<<"IrrCryGameRuntime --manifest game.export.json [--package game.epak] --smoke-test\n";return 0;}}
 if(manifest.empty()){std::cerr<<"--manifest is required\n";return 2;}auto m=irrcry::core::json::Parser(readText(manifest)).parse();if(!m.isObject())throw std::runtime_error("export manifest root must be a JSON object");std::string name,scene,pack;if(!irrcry::core::json::asString(m.get("name"),name)||!irrcry::core::json::asString(m.get("start_scene"),scene))throw std::runtime_error("export manifest lacks name/start_scene");if(package.empty()){if(irrcry::core::json::asString(m.get("pack"),pack)){fs::path rel=irrcry::tools::pathFromUtf8(pack);if(rel.is_absolute()||rel.has_root_name())throw std::runtime_error("manifest package path must be relative");for(const auto&part:rel)if(part=="..")throw std::runtime_error("manifest package path traversal rejected");package=manifest.parent_path()/rel;}else package=manifest.parent_path()/"game.epak";}irrcry::assetfmt::Epak epak;std::string err;if(!irrcry::assetfmt::readEpak(package,epak,&err))throw std::runtime_error("package validation failed: "+err);auto*entry=epak.findPath(scene);if(!entry)throw std::runtime_error("start scene is absent from package index: "+scene);std::vector<std::byte>sceneBytes;if(!epak.read(*entry,sceneBytes,&err))throw std::runtime_error("start scene read failed: "+err);
 std::size_t verified=0;for(const auto&e:epak.entries){std::vector<std::byte>bytes;if(!epak.read(e,bytes,&err))throw std::runtime_error(err);auto tmp=fs::temp_directory_path()/("irrcry-runtime-verify-"+e.guid.toString()+".easset");{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));}irrcry::assetfmt::Asset asset;if(!irrcry::assetfmt::readEAsset(tmp,asset,&err)){fs::remove(tmp);throw std::runtime_error("asset integrity failed for "+e.guid.toString()+": "+err);}fs::remove(tmp);for(const auto&dep:asset.dependencies)if(!epak.find(dep))throw std::runtime_error("unresolved packaged dependency: "+dep.toString());++verified;}
 if(sceneBytes.size()<4||std::to_integer<char>(sceneBytes[0])!='E'||std::to_integer<char>(sceneBytes[1])!='A'||std::to_integer<char>(sceneBytes[2])!='S'||std::to_integer<char>(sceneBytes[3])!='T') {
     throw std::runtime_error("start scene entry is not an EAsset container");
 }
 std::cout<<"Runtime package "<<name<<": verified "<<verified<<" assets; start scene "<<scene<<" loaded into the headless runtime validation layer.\n";
 if(!smoke) std::cout<<"This binary is the headless export-validation runtime. A renderer-enabled game target is supplied by the engine build.\n";
 return 0;
 }catch(const std::exception&e){std::cerr<<"Runtime validation failed: "<<e.what()<<"\n";return 1;}}
