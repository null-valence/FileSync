#pragma once

#include <string>

class UniqueFd {
private:
    int fd_;

public:
    explicit UniqueFd(int fd);
    ~UniqueFd();

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    int get() const;
};

class Connection {
private:
    int socket_fd_;

public:
    enum class RecvStatus {
        Ok,
        Closed,
        Error
    };

    explicit Connection(int socket_fd);
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    bool send_all(const std::string& message);
    bool send_message(const std::string& payload);
    bool receive_exact(char* buffer, std::size_t length);
    RecvStatus receive_message_status(std::string& payload);
    bool receive_message(std::string& payload);
};