#include <iostream>
#include <unordered_set>

#include "scanner.h"
#include "sync.h"
#include "roots.h"

namespace fs = std::filesystem;


int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: filesync <directory> <directory>\n";
        return 1;
    }

    try {
        fs::path rootA = argv[1], rootB = argv[2];
        if(!validate_roots(rootA, rootB)) return 1;
        std::string folderA_name = fs::canonical(rootA).filename();
        std::string folderB_name = fs::canonical(rootB).filename();
    
        auto snapshotA = scan_directory(rootA, rootB, folderA_name, folderB_name), snapshotB = scan_directory(rootB, rootA, folderB_name, folderA_name);
        if(!snapshotA) {
            std::cerr << snapshotA.error();
            return 1;
        }
        if(!snapshotB) {
            std::cerr << snapshotB.error();
            return 1;
        }
        
        auto sync_id = generate_sync_id(rootA, rootB);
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

        auto result = plan_sync(*snapshotA, *snapshotB, state, rootA, rootB);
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
        
        auto execute_result = execute_sync(plan.actions, rootA, rootB);

        if (!execute_result) {
            std::cerr << "Synchronization failed: ";
            print_sync_error(execute_result.error());
            return 1;
        }

        auto final_snapshot = scan_directory(rootA, rootB, folderA_name, folderB_name);
        if(!final_snapshot) {
            std::cerr << final_snapshot.error();
            return 1;
        }
        auto state_result = build_state(skipped_conflicts, state, *final_snapshot, rootA);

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