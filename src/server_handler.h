#pragma once

#include <filesystem>
#include "connection.h"

namespace fs = std::filesystem;

bool handle_client_request(Connection& connection, const fs::path& share_root, bool& clean_exit);