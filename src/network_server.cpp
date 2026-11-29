#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <memory>

#include "connection.h"
#include "roots.h"
#include "file_transfer.h"
#include "scanner.h"
#include "hasher.h"

constexpr int PORT = 5000;

int main() {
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
    address.sin_port = htons(PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_fd.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        std::cerr << "bind: " << strerror(errno) << '\n';
        return 1;
    }

    if (listen(server_fd.get(), 5) == -1) {
        std::cerr << "listen: " << strerror(errno) << '\n';
        return 1;
    }

    std::cout << "Server listening on 127.0.0.1:" << PORT << '\n';

    int client_fd = accept(server_fd.get(), nullptr, nullptr);

    if (client_fd == -1) {
        std::cerr << "accept: " << strerror(errno) << '\n';
        return 1;
    }

    Connection connection(client_fd);

    std::string message;

    if (!connection.receive_message(message)) {
        std::cerr << "Failed to receive request.\n";
        return 1;
    }

    if (message == "PING") {
        std::cout << "Received: " << message << '\n';

        if (!connection.send_message("PONG")) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }

        std::cout << "Sent: PONG\n";
    } else if (message.starts_with("GET ")) {
        std::string requested_path = message.substr(4);
        if(requested_path.empty()) {
            connection.send_message("ERR Invalid path");
            return 1;
        }
        std::optional<fs::path> file_path = resolve_shared_path("filesync-share", requested_path);
        if (!file_path) {
            connection.send_message("ERR Invalid path");
            return 1;
        }
        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }
        if (!transfer_file(*file_path, connection)) {
            std::cerr << "File transfer failed.\n";
            return 1;
        }

        std::cout << "Validated file: " << *file_path << '\n';
    } else if (message == "LIST") {
        auto result = scan_single_directory("filesync-share/");
        if(!result) {
            if (!connection.send_message(result.error())) {
                std::cerr << "Failed to send response.\n";
            }
            return 1;
        }
        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }
        if (!connection.send_message(std::to_string(result->files.size()))) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }

        for(const auto& [relative_path_key, file_info] : result->files) {
            if (!connection.send_message(relative_path_key)) {
                std::cerr << "Failed to send response.\n";
                return 1;
            }
            if (!connection.send_message(std::to_string(file_info.size))) {
                std::cerr << "Failed to send response.\n";
                return 1;
            }
            if (!connection.send_message(std::to_string(file_info.last_modified.time_since_epoch().count()))) {
                std::cerr << "Failed to send response.\n";
                return 1;
            }
        }

    } else if (message.starts_with("HASH ")) {
        std::string requested_path = message.substr(5);
        if(requested_path.empty()) {
            connection.send_message("ERR Invalid path");
            return 1;
        }
        std::optional<fs::path> file_path = resolve_shared_path("filesync-share", requested_path);
        if (!file_path) {
            connection.send_message("ERR Invalid path");
            return 1;
        }
        auto hash = hash_file(*file_path);
        if(!hash) {
            connection.send_message("ERR Hash failed");
            return 1;
        }
        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }
        if (!connection.send_message(*hash)) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }
    }else {
        if (!connection.send_message("ERR Unknown command")) {
            std::cerr << "Failed to send response.\n";
            return 1;
        }
    }

    return 0;
}
