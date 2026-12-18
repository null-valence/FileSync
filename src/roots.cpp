#include "roots.h"

#include <iostream>

bool is_path_prefix(const fs::path& parent, const fs::path& child) {
    auto p = parent.begin();
    auto c = child.begin();

    for (; p != parent.end(); ++p, ++c) {
        if (c == child.end() || *p != *c) {
            return false;
        }
    }

    return true;
}

bool validate_roots(fs::path& rootA, fs::path& rootB) {
    std::error_code ec;

    if (!fs::exists(rootA, ec) || ec) {
        std::cerr << "Source directory does not exist: " << rootA << '\n';
        return false;
    }

    if (!fs::is_directory(rootA, ec) || ec) {
        std::cerr << "Source path is not a directory: " << rootA << '\n';
        return false;
    }

    if (!fs::exists(rootB, ec) || ec) {
        std::cerr << "Destination directory does not exist: " << rootB << '\n';
        return false;
    }

    if (!fs::is_directory(rootB, ec) || ec) {
        std::cerr << "Destination path is not a directory: " << rootB << '\n';
        return false;
    }

    rootA = fs::canonical(rootA);
    rootB = fs::canonical(rootB);

    if (rootA == rootB) {
        std::cerr << "Source and destination cannot be the same directory.\n";
        return false;
    }

    if (is_path_prefix(rootA, rootB) || is_path_prefix(rootB, rootA)) {
        std::cerr << "Source and destination cannot contain one another.\n";
        return false;
    }

    return true;
}

std::optional<fs::path> resolve_shared_path(const fs::path& shared_root, const fs::path& requested_path, bool new_file) {
    if (requested_path.empty() || requested_path.is_absolute()) return std::nullopt;
    for (const auto& part : requested_path) {
        if (part == "..") return std::nullopt;
    }

    std::error_code ec;
    fs::path root = fs::canonical(shared_root, ec);
    if (ec || !fs::is_directory(root, ec) || ec) return std::nullopt;

    fs::path current = root;
    for (const auto& part : requested_path) {
        if (part.empty() || part == ".") continue;
        current /= part;
        auto status = fs::symlink_status(current, ec);
        if (ec) {
            if (ec == std::errc::no_such_file_or_directory && new_file) break;
            return std::nullopt;
        }
        if (fs::is_symlink(status)) return std::nullopt;
    }

    fs::path candidate = root / requested_path;
    fs::path resolved = new_file ? fs::weakly_canonical(candidate, ec) : fs::canonical(candidate, ec);
    if (ec) return std::nullopt;

    if (!is_path_prefix(root, resolved)) return std::nullopt;

    if (!new_file) {
        bool regular = fs::is_regular_file(resolved, ec);
        if (ec || !regular) return std::nullopt;
    }

    return resolved;
}

std::expected<void, ErrorPathType> check_path_type(const fs::path& root, const fs::path& relative_path) {
    std::error_code ec;
    fs::path canonical_root = fs::canonical(root, ec);
    if (ec || !fs::is_directory(canonical_root, ec) || ec) {
        return {};
    }

    fs::path current = canonical_root;
    fs::path rel_current;

    for (const auto& part : relative_path.parent_path()) {
        if (part.empty() || part == ".") continue;
        current /= part;
        rel_current /= part;
        auto status = fs::symlink_status(current, ec);
        if (ec || fs::is_symlink(status)) {
            return {};
        }
        if (fs::is_regular_file(status)) {
            return std::unexpected(ErrorPathType{
                Type::FILE,
                rel_current
            });
        }
    }

    auto status = fs::symlink_status(canonical_root / relative_path, ec);
    if (!ec && fs::is_directory(status)) {
        return std::unexpected(ErrorPathType{
            Type::DIR,
            relative_path
        });
    }

    return {};
}