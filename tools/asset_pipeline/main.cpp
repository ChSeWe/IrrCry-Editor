#include "runtime/AssetManager.h"
#include "../common/ToolArgs.h"

#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>

int main(int argc,char** argv){
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
    if(argc<2){std::cerr<<"Usage: irrcry-asset-check <asset-directory>\n";return 2;}
    const std::filesystem::path root=irrcry::tools::pathFromUtf8(argv[1]);irrcry::runtime::AssetManager assets;
    if(!assets.mountDirectory(root)){std::cerr<<"Asset root is not a readable directory: "<<root<<"\n";return 2;}
    std::size_t checked=0;std::uintmax_t total=0;bool failed=false;
    for(const auto& entry:std::filesystem::recursive_directory_iterator(root,std::filesystem::directory_options::skip_permission_denied)){
        if(!entry.is_regular_file())continue;
        const auto relative=irrcry::tools::genericPathToUtf8(std::filesystem::relative(entry.path(),root));
        const auto data=assets.load(relative);
        if(!data){std::cerr<<"FAIL "<<relative<<"\n";failed=true;continue;}
        ++checked;total+=data->bytes.size();
        std::cout<<std::hex<<std::setw(16)<<std::setfill('0')<<data->contentHash<<std::dec<<"  "<<data->bytes.size()<<"  "<<relative<<"\n";
    }
    std::cout<<"Checked "<<checked<<" files, "<<total<<" bytes\n";
    return failed?1:0;
}
