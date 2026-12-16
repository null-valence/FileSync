#include <arpa/inet.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>

#include "connection.h"
#include "server_handler.h"

namespace fs = std::filesystem;

constexpr uint16_t DEFAULT_PORT = 5000;

int main(int argc, char* argv[]) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage:\n  network_server <local_dir> [port]\n";
        return 1;
    }

    fs::path local_dir = argv[1];
    std::error_code ec;
    if (!fs::exists(local_dir, ec) || ec || !fs::is_directory(local_dir, ec) || ec) {
        std::cerr << "Shared directory does not exist or is not a directory: " << local_dir << '\n';
        return 1;
    }

    uint16_t port = DEFAULT_PORT;
    if (argc == 3) {
        try {
            int parsed = std::stoi(argv[2]);
            if (parsed < 1 || parsed > 65535) {
                throw std::out_of_range("port");
            }
            port = static_cast<uint16_t>(parsed);
        } catch (const std::exception&) {
            std::cerr << "Invalid port: " << argv[2] << '\n';
            return 1;
        }
    }

    UniqueFd server_fd(socket(AF_INET, SOCK_STREAM, 0));
    if (server_fd.get() == -1) {
        std::cerr << "socket: " << strerror(errno) << '\n';
        return 1;
    }

    int opt = 1;
    if (setsockopt(server_fd.get(), SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        std::cerr << "setsockopt: " << strerror(errno) << '\n';
        return 1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_fd.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        std::cerr << "bind: " << strerror(errno) << '\n';
        return 1;
    }
    if (listen(server_fd.get(), 5) == -1) {
        std::cerr << "listen: " << strerror(errno) << '\n';
        return 1;
    }

    std::cout << "Server listening on 0.0.0.0:" << port << '\n';

    while (true) {
        int client_fd = accept(server_fd.get(), nullptr, nullptr);
        if (client_fd == -1) {
            std::cerr << "accept: " << strerror(errno) << '\n';
            continue;
        }

        Connection connection(client_fd);
        bool clean_exit = false;
        while (handle_client_request(connection, local_dir, clean_exit)) {
            std::cout << "request processed\n";
        }
        if (!clean_exit) std::cerr << "ERR Client session ended abruptly.\n";
    }

    return 0;
}