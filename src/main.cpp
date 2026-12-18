#include <iostream>
#include <unordered_set>
#include <unistd.h>
#include <expected>

#include "scanner.h"
#include "sync.h"
#include "roots.h"
#include "network_ops.h"
#include "state.h"

namespace fs = std::filesystem;

namespace {

struct CliConfig {
    bool is_remote = false;
    fs::path rootA;
    std::string remote_id; // Used when is_remote == true
    fs::path rootB;      // Used when is_remote == false
};

bool parse_args(int argc, char* argv[], CliConfig& cfg) {
    if (argc == 3) {
        cfg.is_remote = false;
        cfg.rootA = argv[1];
        cfg.rootB = argv[2];
        return true;
    }

    if (argc == 4 && std::string_view{argv[1]} == "--remote") {
        cfg.is_remote = true;
        cfg.rootA = argv[2];
        cfg.remote_id = argv[3];
        if (cfg.remote_id.empty()) {
            std::cerr << "Remote identifier cannot be empty.\n";
            return false;
        }
        return true;
    }

    std::cerr << "Usage:\n"
              << "  filesync <dirA> <dirB>\n"
              << "  filesync --remote <local_dir> <remote_id>\n";
    return false;
}

}

int main(int argc, char* argv[]) {
    CliConfig cfg;
    if (!parse_args(argc, argv, cfg)) {
        return 1;
    }

    try {
        std::optional<Connection> remote_conn;

        std::optional<std::string> sync_id;

        if (!cfg.is_remote) {
            if (!validate_roots(cfg.rootA, cfg.rootB)) {
                return 1;
            }
            sync_id = generate_sync_id(cfg.rootA, cfg.rootB, false);
        } else {
            auto colon = cfg.remote_id.find(':');
            if (colon == std::string::npos || colon == 0 || colon + 1 >= cfg.remote_id.size()) {
                std::cerr << "Invalid remote address (expected host:port): " << cfg.remote_id << '\n';
                return 1;
            }
            std::string host = cfg.remote_id.substr(0, colon);
            uint16_t port = 0;
            try {
                int p = std::stoi(cfg.remote_id.substr(colon + 1));
                if (p < 1 || p > 65535) throw std::out_of_range("port");
                port = static_cast<uint16_t>(p);
            } catch (const std::exception&) {
                std::cerr << "Invalid port in: " << cfg.remote_id << '\n';
                return 1;
            }

            std::optional<int> fd = connect_tcp(host, port);
            if(!fd) return 1;
            remote_conn.emplace(*fd);

            std::error_code ec;
            if (!fs::exists(cfg.rootA, ec) || ec || !fs::is_directory(cfg.rootA, ec) || ec) {
                std::cerr << "Local directory does not exist or is not a directory: " << cfg.rootA << '\n';
                return 1;
            }
            cfg.rootA = fs::canonical(cfg.rootA, ec);
            if (ec) {
                std::cerr << "Failed to canonicalize local directory: " << cfg.rootA << '\n';
                return 1;
            }
            sync_id = generate_sync_id(cfg.rootA, fs::path("remote:" + cfg.remote_id), true);
        }

        if(!sync_id) {
            std::cerr << "Failed to generate sync ID\n";
            return 1;
        }


        fs::path state_dir;
        const char* xdg_state_home = std::getenv("XDG_STATE_HOME");
        if (xdg_state_home != nullptr && *xdg_state_home != '\0') {
            state_dir = fs::weakly_canonical(xdg_state_home);
        } else {
            const char* home = std::getenv("HOME");
            if(home != nullptr && *home != '\0') {
                state_dir = fs::weakly_canonical(home) / ".local" / "state";
            } else {
                std::cerr << "Failed to find Environment list for XDG_STATE_HOME and HOME\n";
                return 1;
            }
        }
        state_dir /= "filesync";
        const fs::path state_path = state_dir / (*sync_id + ".state");
        SyncState state;
        if(fs::exists(state_path)) {
            auto state_result = load_state(state_path);

            if(!state_result) {
                std::cerr << "Failed to load state: " << state_result.error() << '\n';
                return 1;
            }

            state = *state_result;
        }

        std::expected<Snapshot, std::string> snapshotA, snapshotB;
        if(!cfg.is_remote) {
            std::string folderA_name = cfg.rootA.filename();
            std::string folderB_name = cfg.rootB.filename();

            snapshotA = scan_directory(cfg.rootA, cfg.rootB, folderA_name, folderB_name);
            snapshotB = scan_directory(cfg.rootB, cfg.rootA, folderB_name, folderA_name);
            if(!snapshotA) {
                std::cerr << snapshotA.error() << "\n";
                return 1;
            }
            if(!snapshotB) {
                std::cerr << snapshotB.error() << "\n";
                return 1;
            }

        }else {
            snapshotA = scan_single_directory(cfg.rootA);
            if(!snapshotA) {
                std::cerr << snapshotA.error() << "\n";
                return 1;
            }
            snapshotB = list_file(*remote_conn);
            if(!snapshotB) {
                std::cerr << snapshotB.error() << "\n";
                return 1;
            }
        }

        SyncPlanResult result;
        if(cfg.is_remote) result = plan_sync(*snapshotA, *snapshotB, state, cfg.rootA, cfg.remote_id, &(*remote_conn));
        else result = plan_sync(*snapshotA, *snapshotB, state, cfg.rootA, cfg.rootB);
        if(!result) {
            std::cerr << "Failed to create synchronization plan\n";
            return 1;
        }

        std::unordered_set<std::string> skipped_conflicts;
        if(!result->conflicts.empty()) {
            std::cout << "Conflicts detected:\n";
            skipped_conflicts = resolve_conflict(*result);
        }

        const auto& plan = *result;

        print_sync_plan(plan.actions);

        std::expected<void, SyncError> execute_result = cfg.is_remote
            ? execute_remote_sync(plan.actions, cfg.rootA, cfg.remote_id, *remote_conn)
            : execute_sync(plan.actions, cfg.rootA, cfg.rootB);

        if (!execute_result) {
            if (cfg.is_remote && execute_result.error() != SyncError::NetworkError) {
                if (!end_tcp(*remote_conn)) {
                    std::cerr << "Failed to disconnect\n";
                }
            }
            std::cerr << "Synchronization failed: ";
            print_sync_error(execute_result.error());
            return 1;
        }

        std::expected<Snapshot, std::string> final_snapshot = scan_single_directory(cfg.rootA);
        if(!final_snapshot) {
            std::cerr << final_snapshot.error();
            return 1;
        }
        auto state_result = build_state(skipped_conflicts, state, *final_snapshot, cfg.rootA);

        if (!state_result) {
            std::cerr << "Failed to build state: "
                    << state_result.error() << '\n';
            return 1;
        }

        fs::create_directories(state_dir);
        auto save_result = save_state(state_path, *state_result);

        if (!save_result) {
            std::cerr << "Failed to save state: "
                    << save_result.error() << '\n';
            return 1;
        }
    }
    catch (const fs::filesystem_error& e) {
        std::cerr << "Filesystem error: " << e.what() << '\n';
        return 1;
    }

    return 0;
}