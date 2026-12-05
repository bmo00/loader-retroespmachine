// Changes to one entry of a zip: delete it or rename it. The other entries are copied as they are
// (compressed data is not touched), into a new file. Plain C++ and stdio, tested on the PC.
#pragma once
#include <stdint.h>
#include <functional>
#include <string>

// newName empty: the entry is deleted. The result goes to 'out'; false if the zip cannot be read
// (ZIP64, damaged), the entry is missing, newName is already taken or writing fails.
bool zipRewrite(std::string const & zip, std::string const & entry, std::string const & newName,
                std::string const & out, std::function<void(int percent)> const & progress);
// Where the data of an entry starts, and its method (0 stored, 8 deflate), sizes and CRC32
struct ZipData { uint32_t start, compressed, size, crc; uint16_t method; };
bool zipData(std::string const & zip, std::string const & entry, ZipData & d);
// A name allowed inside a zip: not empty, '/' between folders, no "." or ".." parts, no '\\'
bool zipEntryName(std::string const & name);
