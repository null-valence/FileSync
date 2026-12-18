#pragma once

#include <optional>
#include <string>
#include <cstdint>
#include "connection.h"
#include "file_transfer.h"
#include "scanner.h"

std::optional<int> connect_tcp(const std::string& host, uint16_t port);
std::expected<Snapshot, std::string> list_file(Connection& connection);
bool get_file(Connection& connection, const fs::path& root, const fs::path file_path);
bool put_file(Connection& connection, const fs::path& root, const fs::path& file_path, const fs::path& remote_root = "remote");
bool delete_remote_file(Connection& connection, const fs::path& file_path);
std::optional<std::string> get_hash(Connection& connection, const fs::path& file_path);
bool end_tcp(Connection& connection);
std::optional<bool> check_path(Connection& connection, const fs::path& file_path);