#pragma once

#include <optional>
#include "file_transfer.h"
#include "scanner.h"

std::optional<Snapshot> list_file(Connection& connection);
bool get_file(Connection& connection, const fs::path& root, const fs::path file_path);
bool put_file(Connection& connection, const fs::path& root, const fs::path& file_path);
bool delete_remote_file(Connection& connection, const fs::path& file_path);
std::optional<std::string> get_hash(Connection& connection, const fs::path& file_path);