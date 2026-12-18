#include <iostream>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <memory>

#include "network_ops.h"
#include "protocol.h"
#include "roots.h"

std::optional<int> connect_tcp(const std::string& host, uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res = nullptr;
    const std::string port_str = std::to_string(port);
    int gai_err = getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai_err != 0) {
        std::cerr << "getaddrinfo (" << host << ":" << port << "): "
                  << gai_strerror(gai_err) << '\n';
        return std::nullopt;
    }

    int sock_fd = -1;
    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        int fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) {
            continue;
        }
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) {
            sock_fd = fd;
            break;
        }
        close(fd);
    }

    freeaddrinfo(res);

    if (sock_fd < 0) {
        std::cerr << "Failed to connect to " << host << ":" << port
                  << ": " << std::strerror(errno) << '\n';
        return std::nullopt;
    }

    return sock_fd;
}

std::expected<Snapshot, std::string> list_file(Connection& connection) {
    if (!connection.send_message("LIST")) {
        return std::unexpected("Failed to send request.\n");
    }
    std::string response;

    if (!connection.receive_message(response) || response != "OK") {
        return std::unexpected("Failed to receive response.\n");
    }

    if (!connection.receive_message(response)) {
        return std::unexpected("Failed to receive response.\n");
    }

    std::size_t map_size;
    try {
        long long size = std::stoll(response);
        if (size < 0) throw std::out_of_range("");
        map_size = static_cast<std::size_t>(size);
    } catch (std::exception& e) {
        return std::unexpected("Invalid Snapshot size.\n");
    }

    Snapshot snapshot;
    for (size_t i = 1; i <= map_size; i++) {
        std::string relative_path_key;
        fs::path relative_path;
        uintmax_t size;
        fs::file_time_type last_modified;

        if (!connection.receive_message(response)) {
            return std::unexpected("Failed to receive response.\n");
        }
        relative_path_key = response;
        relative_path = fs::path(relative_path_key);
        if (!connection.receive_message(response)) {
            return std::unexpected("Failed to receive response.\n");
        }
        size = std::stoull(response);
        if (!connection.receive_message(response)) {
            return std::unexpected("Failed to receive response.\n");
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
    if (response.starts_with("ERR ")) {
        std::cerr << response << "\n";
        return false;
    }
    auto source_time = string_to_time(response);
    if (!source_time) {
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

bool put_file(Connection& connection, const fs::path& root, const fs::path& file_path, const fs::path& remote_root) {
    std::error_code ec;
    fs::file_time_type source_time = fs::last_write_time(root / file_path, ec);
    if (ec) {
        std::cerr << "Failed to access Last modified time\n";
        return false;
    }

    if (!connection.send_message("PUT " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return false;
    }

    std::string response;
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    if (response != "OK") {
        if (response.starts_with("ERR ")) {
            std::cerr << response << '\n';
        } else if (response.starts_with("DIR ") || response.starts_with("FILE ")) {
            const bool is_dir = response.starts_with("DIR ");
            const std::string error_path = response.substr(is_dir ? 4 : 5);
            std::cerr << "Error: File type conflict detected.\nPath: "
                      << error_path << '\n'
                      << (is_dir ? remote_root : root) << ": Directory\n"
                      << (is_dir ? root : remote_root) << ": Regular file\nSynchronization aborted.\n";
        } else {
            std::cerr << "Unexpected server response: " << response << '\n';
        }
        return false;
    }

    if (!connection.send_message(time_to_string(source_time))) {
        std::cerr << "Failed to send Last modified time.\n";
        return false;
    }
    if (!connection.receive_message(response)) {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    if (response != "OK") {
        std::cerr << response << "\n";
        return false;
    }
    if (!transfer_file(root / file_path, connection)) {
        std::cerr << "File transfer failed.\n";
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

bool end_tcp(Connection& connection) {
    if (!connection.send_message("END")) {
        std::cerr << "Failed to send request.\n";
        return false;
    }
    std::string response;

    if (!connection.receive_message(response) || response != "Successfully Disconnected.") {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    std::cout << response << '\n';
    return true;
}