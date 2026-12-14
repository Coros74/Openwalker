#include "pwx/host/save_preview.hpp"
#include <fstream>
#include <iostream>
#include <vector>

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    if(!file)return 2;
    std::vector<std::uint8_t> bytes(pwx::host::kHgssSaveSize+1);
    file.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    std::cout<<pwx::host::previewHgssJson(bytes.data(),static_cast<std::size_t>(file.gcount()))<<'\n';
}
