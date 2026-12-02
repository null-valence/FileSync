#include <iostream>

#include "network_ops.h"

std::optional<Snapshot> list_file(Connection& connection) {
    if (!connection.send_message("LIST")) {
        std::cerr << "Failed to send request.\n";
        return std::nullopt;
    }
    std::string response;

    if (!connection.receive_message(response) || response != "OK") {
        std::cerr << "Failed to receive response.\n";
        return std::nullopt;
    }

    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return std::nullopt;
    }

    std::size_t map_size;
    try {
        long long size = std::stoll(response);
        if(size < 0) throw std::out_of_range("");
        map_size = static_cast<std::size_t>(size);
    }
    catch (std::exception& e) {
        std::cerr << "Invalid Snapshot size.\n";
        return std::nullopt;
    }
    
    Snapshot snapshot;
    for(size_t i = 1; i <= map_size; i++) {
        std::string relative_path_key;
        fs::path relative_path;
        uintmax_t size;
        fs::file_time_type last_modified;

        if (!connection.receive_message(response)) {
            std::cerr << "Failed to receive response.\n";
            return std::nullopt;
        }
        relative_path_key = response;
        relative_path = fs::path(relative_path_key);
        if (!connection.receive_message(response)) {
            std::cerr << "Failed to receive response.\n";
            return std::nullopt;
        }
        size = std::stoull(response);
        if (!connection.receive_message(response)) {
            std::cerr << "Failed to receive response.\n";
            return std::nullopt;
        }
        last_modified = fs::file_time_type(fs::file_time_type::duration(std::stoll(response)));

        snapshot.files.insert({relative_path_key, {
            relative_path,
            size,
            last_modified
        }});
    }
    
    return snapshot;
}

bool get_file(Connection& connection, const fs::path& root, const fs::path file_path) {
    if (!connection.send_message("GET " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return false;
    }
    std::string response;
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    if (response == "ERR Invalid path") {
        std::cerr << response << "\n";
        return false;
    }
    auto source_time = string_to_time(response);
    if(!source_time) {
        if (!connection.send_message("ERR Invalid file time type")) {
            std::cerr << "Failed to send response.\n";
        }
        return false;
    }

    if (!connection.send_message("OK")) {
        std::cerr << "Failed to send response.\n";
        return false;
    }
    if (!receive_file(root / file_path, connection, *source_time)) {
        std::cerr << "File reception failed.\n";
        return false;
    }
    if (!connection.receive_message(response) || response != "OK") {
        std::cerr << "Failed to receive response.\n";
        return false;
    }

    return true;
}

bool put_file(Connection& connection, const fs::path& root, const fs::path& file_path) {
    std::error_code ec;
    fs::file_time_type source_time = fs::last_write_time(root / file_path, ec);
    if(ec) {
        std::cerr << "Failed to access Last modified time\n";
        return false;
    }

    if (!connection.send_message("PUT " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return false;
    }
    if (!connection.send_message(time_to_string(source_time))) {
        std::cerr << "Failed to send Last modified time.\n";
        return false;
    }
    std::string response;
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    if (response != "OK") {
        std::cerr << response << "\n";
        return false;
    }
    if (!transfer_file(root / file_path, connection)) {
        std::cerr << "File reception failed.\n";
        return false;
    }
    if (!connection.receive_message(response) || response != "OK") {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    
    return true;
}

bool delete_remote_file(Connection& connection, const fs::path& file_path) {
    if (!connection.send_message("DELETE " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return false;
    }

    std::string response;
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    if (response != "OK") {
        std::cerr << response << "\n";
        return false;
    }
    
    return true;
}

std::optional<std::string> get_hash(Connection& connection, const fs::path& file_path) {
    if (!connection.send_message("HASH " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return std::nullopt;
    }
    std::string response;

    if (!connection.receive_message(response) || response != "OK") {
        std::cerr << "Failed to receive response.\n";
        return std::nullopt;
    }
    
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive hash.\n";
        return std::nullopt;
    }
    return response;
}