#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>

#include "connection.h"
#include "file_transfer.h"
#include "scanner.h"

constexpr int PORT = 5000;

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

bool get_file(Connection& connection, const fs::path& root, const fs::path& file_path) {
    if (!connection.send_message("GET " + file_path.string())) {
        std::cerr << "Failed to send request.\n";
        return false;
    }
    std::string response;

    if (!connection.receive_message(response) || response != "OK") {
        std::cerr << "Failed to receive response.\n";
        return false;
    }
    
    if (!receive_file(root / file_path, connection)) {
        std::cerr << "File reception failed.\n";
        return false;
    }

    std::cout << "Server responded: " << response;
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

int main() {
    int socket_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (socket_fd == -1) {
        std::cerr << "socket: " << strerror(errno) << '\n';
        return 1;
    }

    sockaddr_in server_address{};
    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(PORT);
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(socket_fd, reinterpret_cast<sockaddr*>(&server_address), sizeof(server_address)) == -1) {
        std::cerr << "connect: " << strerror(errno) << '\n';
        close(socket_fd);
        return 1;
    }

    Connection connection(socket_fd);
    
    return 0;
}
