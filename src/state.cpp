#include "state.h"
#include "hasher.h"

#include <fstream>
#include <filesystem>

std::expected<SyncState, std::string> load_state(const fs::path &path) {
    std::ifstream in(path);

    if(!in) return std::unexpected("Failed to open state file");

    int version;
    in >> version;

    if(!in || version != 1) return std::unexpected("Invalid state file version");

    std::string relative_path;
    SyncState state;

    while(std::getline(in >> std::ws, relative_path)) {
        std::string size_string;
        std::string time_string;
        std::string hash;

        if (!std::getline(in, size_string) ||
            !std::getline(in, time_string) ||
            !std::getline(in, hash)
        ) return std::unexpected("Corrupted state file");

        uintmax_t size;
        long long time;

        try {
            size = std::stoull(size_string);
            time = std::stoll(time_string);
        }
        catch (...) {
            return std::unexpected("Invalid state file data");
        }

        state.files[relative_path] = {
            size,
            fs::file_time_type(fs::file_time_type::duration(time)),
            hash
        };
    }

    return state;
}

std::expected<void, std::string> save_state(const fs::path& path, const SyncState& state) {
    fs::path temp_file = path.string() + ".tmp";

    std::ofstream out(temp_file);

    if(!out) return std::unexpected("Failed to open state file for writing");
    out << "1\n";

    for(const auto& [path, file] : state.files) {
        out << path << '\n';
        out << file.size << '\n';
        out << file.last_modified.time_since_epoch().count() << '\n';
        out << file.hash << '\n';
    }

    if(!out) return std::unexpected("Failed while writing state file");
    out.close();
    if (!out) return std::unexpected("Failed to close temporary state file");
    
    std::error_code ec;
    fs::rename(temp_file, path, ec);
    if(ec) {
        fs::remove(temp_file);
        return std::unexpected("Failed to replace state file");
    }

    return {};
}

std::expected<SyncState, std::string> build_state(const std::unordered_set<std::string>& skipped_conflicts, const SyncState& previous_state, const Snapshot& snapshot, const fs::path& root) {
    SyncState state;
    for(const auto& [path, file] : snapshot.files) {
        if(skipped_conflicts.find(path) != skipped_conflicts.end()) {
            auto previous = previous_state.files.find(path);
            if(previous != previous_state.files.end()) {
                state.files.emplace(path, previous->second);
            }
            continue;
        }

        auto hash = hash_file(root / file.relative_path);
        if(!hash) return std::unexpected("Failed to hash file: " + (root / file.relative_path).string());
        
        state.files.emplace(path, FileState{
            file.size,
            file.last_modified,
            *hash
        });
    }
    return state;
}

std::optional<std::string> generate_sync_id(const fs::path& rootA, const fs::path& rootB, const bool& is_remote) {
    std::string pathA = fs::canonical(rootA).string();
    std::string pathB;
    if(!is_remote) pathB = fs::canonical(rootB).string();
    else pathB = rootB.string();
    if(pathB < pathA) std::swap(pathA, pathB);
    std::string combined = pathA + "\n" + pathB;
    
    auto hash = hash_path(combined);
    if(!hash) return std::nullopt;
    return *hash;
}