#pragma once

#include <filesystem>
#include <optional>
#include <chrono>
#include "connection.h"

namespace fs = std::filesystem;

constexpr uintmax_t MAX_FILE_SIZE = 1ULL * 1024 * 1024 * 1024; // 1 GiB

std::string time_to_string(const fs::file_time_type& ftime);
std::optional<fs::file_time_type> string_to_time(const std::string& ftime);

bool transfer_file(fs::path source, Connection& client);
bool receive_file(fs::path destination, Connection& server, const std::optional<fs::file_time_type>& source_time = std::nullopt);