#include "assets_format/EAsset.h"
#include "material/MaterialGraph.h"
#include "shader_lang/ShaderCompiler.h"
#include "shader_lang/ShaderIncludes.h"
#include "../common/ToolArgs.h"

#include <iostream>
#include <fstream>
#include <iterator>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>

int main(int argc,char**argv){
    try {
        irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
        if(argc<3){std::cerr<<"Usage: irrcry-material-compiler <input.eshader|input.emat> <output.easset> [legacy_gl21|kepler_gl33|nvidia_kepler_gl33]\n";return 2;}
        const auto inputPath=irrcry::tools::pathFromUtf8(argv[1]);
        const auto outputPath=irrcry::tools::pathFromUtf8(argv[2]);
        const std::string input=irrcry::tools::pathToUtf8(inputPath),output=irrcry::tools::pathToUtf8(outputPath),targetName=argc>3?argv[3]:"kepler_gl33";
        if(targetName!="legacy_gl21"&&targetName!="kepler_gl33"&&targetName!="nvidia_kepler_gl33")throw std::runtime_error("unknown shader target");
        const auto target=targetName=="legacy_gl21"?irrcry::shader::Target::LegacyGL21:(targetName=="nvidia_kepler_gl33"?irrcry::shader::Target::KeplerGL33Nvidia:irrcry::shader::Target::KeplerGL33);
        const auto extension=inputPath.extension().string();
        irrcry::assetfmt::Asset asset;asset.guid=irrcry::assetfmt::Guid("shader-cache:"+input+":"+targetName);
        std::string code,metadata="target="+targetName+"\nsource="+input+"\n";
        if(target==irrcry::shader::Target::KeplerGL33Nvidia) metadata+="driver_compile=async_shared_context\nprogram_binary=GL_ARB_get_program_binary_if_supported\nworker_count=1\nprogram_registry=deduplicated\n";
        if(extension==".emat"){
            irrcry::material::Graph graph;std::string error;
            if(!irrcry::material::loadGraphJson(inputPath,graph,&error))throw std::runtime_error("material graph: "+error);
            irrcry::material::Compiler compiler;auto compiled=compiler.compile(graph,target);
            if(!compiled.shader.success)throw std::runtime_error(compiled.diagnostics.empty()?"material graph compilation failed":compiled.diagnostics.front());
            code=compiled.shader.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.shader.fragmentSource;
            asset.type=irrcry::assetfmt::AssetType::Material;metadata+="cacheKey="+std::to_string(compiled.cacheKey)+"\nparameters="+std::to_string(compiled.parameters.size());
        }else if(extension==".eshader"){
            std::ifstream f(inputPath,std::ios::binary);if(!f)throw std::runtime_error("cannot open shader source");
            std::string source((std::istreambuf_iterator<char>(f)),{});
            irrcry::shader::IncludeOptions includeOptions; includeOptions.allowedRoot = inputPath.parent_path();
            const auto expanded = irrcry::shader::preprocessIncludes(source, inputPath, includeOptions);
            if (!expanded.success) throw std::runtime_error("shader include error " + irrcry::tools::pathToUtf8(expanded.diagnostic.file) + ":" + std::to_string(expanded.diagnostic.line) + ": " + expanded.diagnostic.message);
            auto compiled=irrcry::shader::compile(expanded.source,target);
            if(!compiled.success)throw std::runtime_error(std::to_string(compiled.diagnostic.line)+":"+std::to_string(compiled.diagnostic.column)+": "+compiled.diagnostic.message);
            code=compiled.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.fragmentSource;asset.type=irrcry::assetfmt::AssetType::ShaderCache;metadata+="uniforms="+std::to_string(compiled.uniforms.size());
        }else throw std::runtime_error("input must have .eshader or .emat extension");
        irrcry::assetfmt::Chunk shader;shader.id=irrcry::assetfmt::ChunkShader;shader.bytes.resize(code.size());std::memcpy(shader.bytes.data(),code.data(),code.size());asset.chunks.push_back(std::move(shader));
        irrcry::assetfmt::Chunk meta;meta.id=irrcry::assetfmt::ChunkMeta;meta.bytes.resize(metadata.size());std::memcpy(meta.bytes.data(),metadata.data(),metadata.size());asset.chunks.push_back(std::move(meta));
        irrcry::tools::createParentDirectories(outputPath);
        std::string error;if(!irrcry::assetfmt::writeEAsset(outputPath,asset,&error))throw std::runtime_error(error);
        std::cout<<"Compiled "<<input<<" to "<<output<<"\n";return 0;
    }catch(const std::exception&e){std::cerr<<"material compiler error: "<<e.what()<<"\n";return 1;}
}
