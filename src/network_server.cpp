#include <arpa/inet.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <iostream>

#include "connection.h"
#include "server_handler.h"

constexpr int PORT = 5000;

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage:\n" << "  network_server <local_dir>\n";
        return 1;
    }
    fs::path local_dir = argv[1];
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

    while (true) {
        int client_fd = accept(server_fd.get(), nullptr, nullptr);
        if (client_fd == -1) {
            std::cerr << "accept: " << strerror(errno) << '\n';
            return 1;
        }
    
        Connection connection(client_fd);

        while (handle_client_request(connection, local_dir)) {
            std::cout << "request processed\n";
        }
        std::cerr << "client session ended\n";
    }

    return 0;
}
