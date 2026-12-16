#pragma once

#include <vector>
#include <filesystem>
#include <expected>

#include "scanner.h"
#include "state.h"
#include "connection.h"

namespace fs = std::filesystem;

enum class SyncDirection {
    AtoB,
    BtoA
};

enum class ActionType {
    Copy,
    Delete,
    Update
};

struct SyncAction {
    ActionType type;
    SyncDirection direction;
    fs::path relative_path;
};

struct SyncConflict {
    fs::path relative_path;
};

struct SyncPlan {
    std::vector<SyncAction> actions;
    std::vector<SyncConflict> conflicts;
};

enum class PathRole {
    Source,
    Destination
};

enum class SyncError {
    SourceNotFound,
    DestinationNotFound,
    PermissionDenied,
    FilesystemError,
    InvalidPath,
    NetworkError
};

enum class ChangeStatus {
    Unchanged,
    Changed,
    Error
};

using SyncPlanResult = std::expected<SyncPlan, SyncError>;

SyncPlanResult plan_sync(const Snapshot& snapshotA, const Snapshot& snapshotB, const SyncState& state, const fs::path& rootA, const fs::path& rootB, Connection* network_conn = nullptr);
void print_sync_error(SyncError error);
void print_sync_plan(const std::vector<SyncAction>& actions);
std::expected<void, SyncError> execute_sync(const std::vector<SyncAction>& actions, const fs::path& rootA, const fs::path& rootB);
std::expected<void, SyncError> execute_remote_sync(const std::vector<SyncAction>& actions, const fs::path& rootA, const fs::path& rootB, Connection& network_conn);
std::unordered_set<std::string> resolve_conflict(SyncPlan& plan);