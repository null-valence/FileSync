#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>

#include "connection.h"
#include "roots.h"
#include "file_transfer.h"

constexpr int PORT = 5000;

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1) {
        std::cerr << "socket: " << strerror(errno) << '\n';
        return 1;
    }
    
    int opt = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        std::cerr << "setsockopt: " << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        std::cerr << "bind: " << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    if (listen(server_fd, 5) == -1) {
        std::cerr << "listen: " << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    std::cout << "Server listening on 127.0.0.1:" << PORT << '\n';

    int client_fd = accept(server_fd, nullptr, nullptr);

    if (client_fd == -1) {
        std::cerr << "accept: " << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    Connection connection(client_fd);

    std::string message;

    if (!connection.receive_message(message)) {
        std::cerr << "Failed to receive request.\n";
        close(server_fd);
        return 1;
    }

    if (message == "PING") {
        std::cout << "Received: " << message << '\n';

        if (!connection.send_message("PONG")) {
            std::cerr << "Failed to send response.\n";
            close(server_fd);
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
    } else {
        if (!connection.send_message("ERR Unknown command")) {
            std::cerr << "Failed to send response.\n";
            close(server_fd);
            return 1;
        }
    }

    close(server_fd);
    return 0;
}
