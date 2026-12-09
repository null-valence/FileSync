#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <filesystem>
#include <optional>


namespace fs = std::filesystem;
constexpr int MAX_MESSAGE_SIZE = 16*1024*1024; // 16 MiB

std::string time_to_string(const fs::file_time_type& ftime);
std::optional<fs::file_time_type> string_to_time(const std::string& ftime);
std::array<std::uint8_t, 4> encode_length(std::uint32_t length);
std::uint32_t decode_length(const std::array<std::uint8_t, 4>& length);