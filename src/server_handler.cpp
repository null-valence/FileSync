#include "server_handler.h"

#include <iostream>
#include <optional>
#include <string>
#include <system_error>

#include "file_transfer.h"
#include "protocol.h"
#include "hasher.h"
#include "roots.h"
#include "scanner.h"

bool handle_client_request(Connection& connection, const fs::path& share_root, bool& clean_exit) {
    std::string message;
    switch (connection.receive_message_status(message)) {
        case Connection::RecvStatus::Ok:
            break;
        case Connection::RecvStatus::Closed:
            clean_exit = true;
            return false;
        case Connection::RecvStatus::Error:
            std::cerr << "Failed to receive request.\n";
            return false;
    }

    if (message == "PING") {
        std::cout << "Received: " << message << '\n';
        if (!connection.send_message("PONG")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        std::cout << "Sent: PONG\n";
        return true;
    }

    if (message == "END") {
        std::cout << "Requested to end session...\n";
        if (!connection.send_message("Successfully Disconnected.")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        std::cout << "Client session ended successfully.\n";
        clean_exit = true;
        return false;
    }

    if (message.starts_with("GET ")) {
        std::string requested_path = message.substr(4);
        if (requested_path.empty()) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::optional<fs::path> file_path = resolve_shared_path(share_root, requested_path);
        if (!file_path) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::error_code ec;
        fs::file_time_type source_time = fs::last_write_time(*file_path, ec);
        if (ec) {
            if (!connection.send_message("ERR Failed to access Last modified time.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message(time_to_string(source_time))) {
            std::cerr << "Failed to send last modified time.\n";
            return false;
        }

        std::string response;
        if (!connection.receive_message(response)) {
            std::cerr << "Failed to receive response.\n";
            return false;
        }
        if (response != "OK") {
            std::cerr << response << '\n';
            return true;
        }

        if (!transfer_file(*file_path, connection)) {
            std::cerr << "File transfer failed.\n";
            return false;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        return true;
    }

    if (message == "LIST") {
        auto result = scan_single_directory(share_root);
        if (!result) {
            if (!connection.send_message(result.error())) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }

        if (!connection.send_message(std::to_string(result->files.size()))) {
            std::cerr << "Failed to send response.\n";
            return false;
        }

        for (const auto& [relative_path_key, file_info] : result->files) {
            if (!connection.send_message(relative_path_key)) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            if (!connection.send_message(std::to_string(file_info.size))) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            if (!connection.send_message(std::to_string(file_info.last_modified.time_since_epoch().count()))) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
        }
        return true;
    }

    if (message.starts_with("HASH ")) {
        std::string requested_path = message.substr(5);
        if (requested_path.empty()) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::optional<fs::path> file_path = resolve_shared_path(share_root, requested_path);
        if (!file_path) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        auto hash = hash_file(*file_path);
        if (!hash) {
            if (!connection.send_message("ERR Hash failed.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        if (!connection.send_message(*hash)) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        return true;
    }

    if (message.starts_with("PUT ")) {
        std::string requested_path = message.substr(4);
        fs::path req_path(requested_path);
        bool has_parent_ref = false;
        for (const auto& part : req_path) {
            if (part == "..") {
                has_parent_ref = true;
                break;
            }
        }
        if (req_path.empty() || req_path.is_absolute() || has_parent_ref) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        auto check = check_path_type(share_root, req_path);
        if (!check) {
            std::string error_type = (check.error().type == Type::FILE) ? "FILE" : "DIR";
            if (!connection.send_message(error_type + " " + check.error().error_path.string())) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::optional<fs::path> file_path = resolve_shared_path(share_root, req_path, true);
        if (!file_path) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }

        std::string response;
        if (!connection.receive_message(response)) {
            std::cerr << "Failed to receive response.\n";
            return false;
        }

        auto source_time = string_to_time(response);
        if (!source_time) {
            if (!connection.send_message("ERR Invalid file time type.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }

        if (!receive_file(*file_path, connection, *source_time)) {
            std::cerr << "File transfer failed.\n";
            return false;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        return true;
    }

    if (message.starts_with("DELETE ")) {
        std::string requested_path = message.substr(7);
        if (requested_path.empty()) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::optional<fs::path> file_path = resolve_shared_path(share_root, requested_path, false);
        if (!file_path) {
            if (!connection.send_message("ERR Invalid path.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        std::error_code ec;
        fs::remove(*file_path, ec);
        if (ec) {
            if (!connection.send_message("ERR File deletion failed.")) {
                std::cerr << "Failed to send response.\n";
                return false;
            }
            return true;
        }

        if (!connection.send_message("OK")) {
            std::cerr << "Failed to send response.\n";
            return false;
        }
        return true;
    }

    if (!connection.send_message("ERR Unknown command")) {
        std::cerr << "Failed to send response.\n";
        return false;
    }
    return true;
}