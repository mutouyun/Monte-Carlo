#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace five::core {

// Lowercase hex SHA-256. Used for canonical config hashes, golden vectors and
// future model/dataset digests; no external dependency.
std::string sha256_hex(const void* data, std::size_t size);
std::string sha256_hex(std::string_view data);

}  // namespace five::core
