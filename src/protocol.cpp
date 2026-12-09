#include "protocol.h"
#include <arpa/inet.h>
#include <cstring>
#include <charconv>

std::string time_to_string(const fs::file_time_type& ftime) {
    using Rep = fs::file_time_type::duration::rep;
    std::string serialized_time = std::to_string(ftime.time_since_epoch().count());
    return serialized_time;
}

std::optional<fs::file_time_type> string_to_time(const std::string& ftime) {
    using Duration = fs::file_time_type::duration;
    using Rep = Duration::rep;

    Rep ticks = 0;
    auto [ptr, ec] = std::from_chars(ftime.data(), ftime.data() + ftime.size(), ticks);
    if (ec != std::errc{} || ptr != ftime.data() + ftime.size()) {
        return std::nullopt;
    }
    fs::file_time_type restored_time{Duration{ticks}};
    return restored_time;
}

std::array<std::uint8_t, 4> encode_length(std::uint32_t length) {
    std::array<std::uint8_t, 4> payload_length;
    length = htonl(length);
    memcpy(payload_length.data(), &length, sizeof(length));
    return payload_length;
}

std::uint32_t decode_length(const std::array<std::uint8_t, 4>& length) {
    std::uint32_t payload_length;
    memcpy(&payload_length, length.data(), length.size());
    payload_length = ntohl(payload_length);
    return payload_length;
}