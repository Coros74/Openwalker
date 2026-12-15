#pragma once
#include <cstdio>
#include <cstdint>
#include <string>
namespace pwx::platform {
struct WaveInfo {
    unsigned rate=0,channels=0;
    std::uint32_t offset=0,frames=0,begin=0,end=0;
};
bool inspectPickerWave(std::FILE*,WaveInfo&);
bool installPickerWave(const std::string& staged,const std::string& target);
}
