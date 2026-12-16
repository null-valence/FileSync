#include "connection.h"
#include "protocol.h"

#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>

UniqueFd::UniqueFd(int fd) : fd_(fd) {}

UniqueFd::~UniqueFd() {
    if (fd_ >= 0) {
        close(fd_);
    }
}

int UniqueFd::get() const {
    return fd_;
}

Connection::Connection(int socket_fd) : socket_fd_(socket_fd) {}

Connection::~Connection() {
    if (socket_fd_ != -1) {
        close(socket_fd_);
    }
}

bool Connection::send_all(const std::string& message) {
    std::size_t sent = 0;
    while (sent < message.size()) {
        ssize_t n = send(socket_fd_, message.data() + sent, message.size() - sent, MSG_NOSIGNAL);
        if (n == -1 && errno == EINTR) continue;
        if (n <= 0) return false;

        sent += static_cast<std::size_t>(n);
    }

    return true;
}

bool Connection::send_message(const std::string& payload) {
    if (payload.size() > UINT32_MAX) return false;
    std::array<std::uint8_t, 4> payload_length = encode_length(payload.size());
    std::string length;
    for (auto& bits : payload_length) length += static_cast<char>(bits);

    if (!send_all(length)) return false;
    if (!send_all(payload)) return false;
    return true;
}

bool Connection::receive_exact(char* buffer, std::size_t length) {
    std::size_t received = 0;

    while (received < length) {
        ssize_t n = recv(socket_fd_, buffer + received, length - received, 0);

        if (n == -1 && errno == EINTR) continue;
        if (n <= 0) return false;

        received += static_cast<std::size_t>(n);
    }

    return true;
}

Connection::RecvStatus Connection::receive_message_status(std::string& payload) {
    char buffer[4];
    std::size_t received = 0;

    while (received < 4) {
        ssize_t n = recv(socket_fd_, buffer + received, 4 - received, 0);
        if (n == -1 && errno == EINTR) continue;
        if (n == 0) {
            return (received == 0) ? RecvStatus::Closed : RecvStatus::Error;
        }
        if (n < 0) return RecvStatus::Error;

        received += static_cast<std::size_t>(n);
    }

    std::array<std::uint8_t, 4> length;
    std::memcpy(length.data(), buffer, sizeof length);
    std::uint32_t payload_length = decode_length(length);
    if (payload_length > MAX_MESSAGE_SIZE) return RecvStatus::Error;

    payload.clear();
    if (payload_length == 0) return RecvStatus::Ok;

    payload.resize(payload_length);
    if (!receive_exact(payload.data(), payload_length)) return RecvStatus::Error;

    return RecvStatus::Ok;
}

bool Connection::receive_message(std::string& payload) {
    return receive_message_status(payload) == RecvStatus::Ok;
}