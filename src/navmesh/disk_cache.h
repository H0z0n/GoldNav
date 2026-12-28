#pragma once
#include "nav_generator.h"
#include <string>

namespace goldnav {
uint32_t Checksum(const void* data, size_t size, uint32_t previous = 0);
bool FileChecksum(const std::string& path, uint32_t& result);
bool MakeCacheDir(const std::string& path);
bool ValidMapName(const std::string& name);
bool AtomicWrite(const std::string& file,const void* header,size_t bytes,const void* data,size_t size);
bool SaveGrid(const std::string& file, const NavGrid& grid, const NavGenConfig& config, uint32_t bsp, uint32_t geometry);
bool LoadGrid(const std::string& file, NavGrid& grid, const NavGenConfig& config, uint32_t bsp, uint32_t geometry);
}
