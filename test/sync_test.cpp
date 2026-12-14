#include <gtest/gtest.h>
#include <unistd.h>

#include <chrono>
#include <fstream>
#include <string>

#include "hasher.h"
#include "roots.h"
#include "sync.h"

namespace {

fs::path make_test_base(const std::string& suffix = "") {
    std::string name = "fs_sync_test_" + std::to_string(::getpid());
    if (!suffix.empty()) {
        name += "_" + suffix;
    }
    fs::path base = fs::temp_directory_path() / name;
    fs::remove_all(base);
    return base;
}

}  // namespace

// Test 1
TEST(PlanSync, EmptyDirectories) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->actions.empty());
    EXPECT_TRUE(result->conflicts.empty());

    fs::remove_all(base);
}

// Test 2
TEST(PlanSync, AChangedBUnchanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
        std::ofstream(rootB / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootB / "file.txt");
    fs::last_write_time(
        rootA / "file.txt",
        old_time + std::chrono::seconds(1)
    );

    snapshotA.files["file.txt"] = {
        "file.txt",
        3,
        fs::last_write_time(rootA / "file.txt")
    };

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        old_time
    };

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootB / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    ASSERT_EQ(result->actions.size(), 1);
    EXPECT_TRUE(result->conflicts.empty());

    EXPECT_EQ(result->actions[0].type, ActionType::Update);
    EXPECT_EQ(result->actions[0].direction, SyncDirection::AtoB);
    EXPECT_EQ(result->actions[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 3
TEST(PlanSync, AUnchangedBChanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootB / "file.txt") << "NEW";
        std::ofstream(rootA / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootA / "file.txt");
    fs::last_write_time(
        rootB / "file.txt",
        old_time + std::chrono::seconds(1)
    );

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        fs::last_write_time(rootB / "file.txt")
    };

    snapshotA.files["file.txt"] = {
        "file.txt",
        3,
        old_time
    };

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootA / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    ASSERT_EQ(result->actions.size(), 1);
    EXPECT_TRUE(result->conflicts.empty());

    EXPECT_EQ(result->actions[0].type, ActionType::Update);
    EXPECT_EQ(result->actions[0].direction, SyncDirection::BtoA);
    EXPECT_EQ(result->actions[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 4
TEST(PlanSync, AChangedBChanged_Same) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    const fs::path rootC = base / "C";
    fs::create_directories(rootA);
    fs::create_directories(rootB);
    fs::create_directories(rootC);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
        std::ofstream(rootB / "file.txt") << "NEW";
        std::ofstream(rootC / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootC / "file.txt");

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootC / "file.txt")
    };

    snapshotA.files["file.txt"] = {
        "file.txt",
        3,
        old_time + std::chrono::seconds(1)
    };

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        old_time + std::chrono::seconds(2)
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->actions.empty());
    EXPECT_TRUE(result->conflicts.empty());

    fs::remove_all(base);
}

// Test 5
TEST(PlanSync, AChangedBChanged_Diff) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    const fs::path rootC = base / "C";
    fs::create_directories(rootA);
    fs::create_directories(rootB);
    fs::create_directories(rootC);

    {
        std::ofstream(rootA / "file.txt") << "NEW1";
        std::ofstream(rootB / "file.txt") << "NEW2";
        std::ofstream(rootC / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootC / "file.txt");

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootC / "file.txt")
    };

    snapshotA.files["file.txt"] = {
        "file.txt",
        3,
        old_time + std::chrono::seconds(1)
    };

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        old_time + std::chrono::seconds(2)
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->actions.empty());
    ASSERT_EQ(result->conflicts.size(), 1);
    EXPECT_EQ(result->conflicts[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 6
TEST(PlanSync, ADeletedBUnchanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootB / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootB / "file.txt");

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        old_time
    };

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootB / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    ASSERT_EQ(result->actions.size(), 1);
    EXPECT_TRUE(result->conflicts.empty());

    EXPECT_EQ(result->actions[0].type, ActionType::Delete);
    EXPECT_EQ(result->actions[0].direction, SyncDirection::AtoB);
    EXPECT_EQ(result->actions[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 7
TEST(PlanSync, ADeletedBChanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    const fs::path rootC = base / "C";
    fs::create_directories(rootA);
    fs::create_directories(rootB);
    fs::create_directories(rootC);

    {
        std::ofstream(rootB / "file.txt") << "NEW";
        std::ofstream(rootC / "file.txt") << "OLD";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    auto old_time = fs::last_write_time(rootC / "file.txt");

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        old_time + std::chrono::seconds(1)
    };

    state.files["file.txt"] = {
        3,
        old_time,
        *hash_file(rootC / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->actions.empty());
    ASSERT_EQ(result->conflicts.size(), 1);
    EXPECT_EQ(result->conflicts[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 8
TEST(PlanSync, AChangedBNoFile) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    snapshotA.files["file.txt"] = {
        "file.txt",
        3,
        fs::last_write_time(rootA / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    ASSERT_EQ(result->actions.size(), 1);
    EXPECT_TRUE(result->conflicts.empty());

    EXPECT_EQ(result->actions[0].type, ActionType::Copy);
    EXPECT_EQ(result->actions[0].direction, SyncDirection::AtoB);
    EXPECT_EQ(result->actions[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 9
TEST(PlanSync, ANoFileBChanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootB / "file.txt") << "NEW";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    snapshotB.files["file.txt"] = {
        "file.txt",
        3,
        fs::last_write_time(rootB / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    ASSERT_EQ(result->actions.size(), 1);
    EXPECT_TRUE(result->conflicts.empty());

    EXPECT_EQ(result->actions[0].type, ActionType::Copy);
    EXPECT_EQ(result->actions[0].direction, SyncDirection::BtoA);
    EXPECT_EQ(result->actions[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 10
TEST(PlanSync, AChangedBChanged) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW1";
        std::ofstream(rootB / "file.txt") << "NEW2";
    }

    Snapshot snapshotA;
    Snapshot snapshotB;
    SyncState state;

    snapshotA.files["file.txt"] = {
        "file.txt",
        4,
        fs::last_write_time(rootA / "file.txt")
    };
    snapshotB.files["file.txt"] = {
        "file.txt",
        4,
        fs::last_write_time(rootB / "file.txt")
    };

    auto result = plan_sync(
        snapshotA,
        snapshotB,
        state,
        rootA,
        rootB
    );

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->actions.empty());
    ASSERT_EQ(result->conflicts.size(), 1);
    EXPECT_EQ(result->conflicts[0].relative_path, "file.txt");

    fs::remove_all(base);
}

// Test 11
TEST(State, SaveAndLoad) {
    const fs::path base = make_test_base();
    const fs::path root = base;
    fs::create_directories(root);

    {
        std::ofstream(root / "file1.txt") << "NEW1";
        std::ofstream(root / "file2.txt") << "NEW_2";
    }

    SyncState state;

    state.files["file1.txt"] = {
        4,
        fs::last_write_time(root / "file1.txt"),
        *hash_file(root / "file1.txt")
    };
    state.files["file2.txt"] = {
        5,
        fs::last_write_time(root / "file2.txt"),
        *hash_file(root / "file2.txt")
    };

    auto result1 = save_state(
        root / "state.txt",
        state
    );

    ASSERT_TRUE(result1.has_value());

    auto result2 = load_state(
        root / "state.txt"
    );

    ASSERT_TRUE(result2.has_value());

    const auto& loaded_state = *result2;
    ASSERT_EQ(state.files.size(), loaded_state.files.size());

    for (const auto& [path, file] : state.files) {
        auto it = loaded_state.files.find(path);

        ASSERT_NE(it, loaded_state.files.end());

        EXPECT_EQ(it->second.size, file.size);
        EXPECT_EQ(it->second.last_modified, file.last_modified);
        EXPECT_EQ(it->second.hash, file.hash);
    }

    fs::remove_all(base);
}

// Test 12
TEST(State, SaveAndLoad_Corrupt) {
    const fs::path base = make_test_base();
    const fs::path root = base;
    fs::create_directories(root);

    {
        std::ofstream(root / "state.txt") << "1\nfile.txt\nnot-a-number\n123456\nabcdef";
    }

    auto result = load_state(root / "state.txt");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Invalid state file data");

    fs::remove_all(base);
}

// Test 13
TEST(State, SaveAndLoad_Malform) {
    const fs::path base = make_test_base();
    const fs::path root = base;
    fs::create_directories(root);

    {
        std::ofstream(root / "state.txt") << "1\nfile.txt\n4";
    }

    auto result = load_state(root / "state.txt");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Corrupted state file");

    fs::remove_all(base);
}

// Test 14
TEST(Execute, Copy) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
    }
    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Copy,
        SyncDirection::AtoB,
        "file.txt"
    });

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(fs::exists(rootB / "file.txt"));

    std::ifstream in(rootB / "file.txt");
    std::string content;
    std::getline(in, content);

    ASSERT_EQ(content, "NEW");

    fs::remove_all(base);
}

// Test 15
TEST(Execute, Copy_Fail) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Copy,
        SyncDirection::AtoB,
        "file.txt"
    });

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_FALSE(result.has_value());
    ASSERT_EQ(result.error(), SyncError::SourceNotFound);

    fs::remove_all(base);
}

// Test 16
TEST(Execute, Delete) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootB / "file.txt") << "NEW";
    }
    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Delete,
        SyncDirection::AtoB,
        "file.txt"
    });

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_TRUE(result.has_value());
    ASSERT_FALSE(fs::exists(rootB / "file.txt"));

    fs::remove_all(base);
}

// Test 17
TEST(Execute, Update) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
        std::ofstream(rootB / "file.txt") << "OLD";
    }
    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Update,
        SyncDirection::AtoB,
        "file.txt"
    });

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(fs::exists(rootB / "file.txt"));

    std::ifstream in(rootB / "file.txt");
    std::string content;
    std::getline(in, content);

    ASSERT_EQ(content, "NEW");

    fs::remove_all(base);
}

// Test 18
TEST(State, BuildState) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
    }

    auto snapshot = scan_directory(rootA, rootB, "A", "B");
    ASSERT_TRUE(snapshot);
    std::unordered_set<std::string> skipped_conflicts;
    SyncState previous_state;
    auto result = build_state(skipped_conflicts, previous_state, *snapshot, rootA);

    ASSERT_TRUE(result.has_value());

    const auto& state = *result;

    ASSERT_EQ(state.files.size(), 1);

    const auto& file = state.files.at("file.txt");

    ASSERT_EQ(file.size, 3);
    ASSERT_FALSE(file.hash.empty());

    fs::remove_all(base);
}

// Test 19
TEST(Execute, Copy_BtoA) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootB / "file.txt") << "FROM B";
    }

    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Copy,
        SyncDirection::BtoA,
        "file.txt"
    });

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(fs::exists(rootA / "file.txt"));

    std::ifstream in(rootA / "file.txt");
    std::string content;
    std::getline(in, content);

    ASSERT_EQ(content, "FROM B");

    fs::remove_all(base);
}

// Test 20
TEST(Conflict, Skip) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "OLD";
    }

    SyncState previous_state;
    std::unordered_set<std::string> skipped_conflicts;
    auto snapshot = scan_directory(rootA, rootB, "A", "B");
    ASSERT_TRUE(snapshot);
    auto result = build_state(skipped_conflicts, previous_state, *snapshot, rootA);

    ASSERT_TRUE(result.has_value());
    previous_state = *result;

    {
        std::ofstream(rootA / "file.txt") << "NEW_A";
    }

    snapshot = scan_directory(rootA, rootB, "A", "B");
    ASSERT_TRUE(snapshot);
    skipped_conflicts.emplace("file.txt");
    result = build_state(skipped_conflicts, previous_state, *snapshot, rootA);

    ASSERT_TRUE(result.has_value());
    const auto& state = *result;

    ASSERT_EQ(state.files.size(), 1);

    const auto& file = state.files.at("file.txt");

    ASSERT_EQ(file.size, 3);
    ASSERT_EQ(file.last_modified, previous_state.files.at("file.txt").last_modified);
    ASSERT_EQ(file.hash, previous_state.files.at("file.txt").hash);

    fs::remove_all(base);
}

// Test 21
TEST(Execute, Update_temp) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    {
        std::ofstream(rootA / "file.txt") << "NEW";
        std::ofstream(rootB / "file.txt") << "OLD";
    }
    std::vector<SyncAction> actions;
    actions.push_back({
        ActionType::Update,
        SyncDirection::AtoB,
        "file.txt"
    });

    std::ifstream before(rootB / "file.txt");
    std::string old_content;
    std::getline(before, old_content);
    ASSERT_EQ(old_content, "OLD");

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(fs::exists(rootB / "file.txt"));

    std::ifstream in(rootB / "file.txt");
    std::string content;
    std::getline(in, content);

    ASSERT_EQ(content, "NEW");

    fs::path temp_file = rootB / ".filesync-file.txt.tmp";
    ASSERT_FALSE(fs::exists(temp_file));

    fs::remove_all(base);
}

// Test 22
TEST(State, SaveAtomic) {
    const fs::path base = make_test_base();
    const fs::path root = base;
    fs::create_directories(root);

    const fs::path state_path = root / "state";

    SyncState state;
    state.files["file.txt"] = {
        5,
        fs::file_time_type{},
        "abc123"
    };

    auto result = save_state(state_path, state);

    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(fs::exists(state_path));
    ASSERT_FALSE(fs::exists(state_path.string() + ".tmp"));

    auto loaded = load_state(state_path);

    ASSERT_TRUE(loaded.has_value());
    ASSERT_EQ(loaded->files.at("file.txt").size, 5);
    ASSERT_EQ(loaded->files.at("file.txt").hash, "abc123");

    fs::remove_all(base);
}

// Test 23
TEST(Execute, RejectsUnsafeRelativePath) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    std::vector<SyncAction> actions = {
        {ActionType::Copy, SyncDirection::AtoB, "../outside.txt"}
    };

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), SyncError::InvalidPath);

    fs::remove_all(base);
}

// Test 24
TEST(Scanner, RejectsSymlinks) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    fs::create_directories(rootA);
    fs::create_directories(rootB);

    fs::path target = rootA / "target.txt";
    fs::path link = rootA / "link.txt";

    std::ofstream(target) << "hello";
    fs::create_symlink(target, link);

    auto result = scan_directory(rootA, rootB, "A", "B");

    EXPECT_FALSE(result);

    fs::remove_all(base);
}

// Test 25
TEST(Execute, RejectsSymlinkInParentDirectory) {
    const fs::path base = make_test_base();
    const fs::path rootA = base / "A";
    const fs::path rootB = base / "B";
    const fs::path external = base / "external";

    fs::create_directories(rootA / "docs");
    fs::create_directories(rootB);
    fs::create_directories(external);

    std::ofstream(rootA / "docs" / "notes.txt") << "hello";
    std::ofstream(external / "notes.txt") << "untouched";

    fs::create_directory_symlink(external, rootB / "docs");

    std::vector<SyncAction> actions = {
        {ActionType::Copy, SyncDirection::AtoB, "docs/notes.txt"}
    };

    auto result = execute_sync(actions, rootA, rootB);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), SyncError::InvalidPath);

    std::ifstream file(external / "notes.txt");
    std::string content;
    file >> content;
    EXPECT_EQ(content, "untouched");

    fs::remove_all(base);
}

// Test 26
TEST(Roots, AcceptsSeparateDirectories) {
    const fs::path base = make_test_base("roots-valid");
    const fs::path a = base / "A";
    const fs::path b = base / "B";
    fs::create_directories(a);
    fs::create_directories(b);

    auto rootA = a;
    auto rootB = b;

    EXPECT_TRUE(validate_roots(rootA, rootB));

    fs::remove_all(base);
}

// Test 27
TEST(Roots, RejectsSameDirectory) {
    const fs::path base = make_test_base("roots-same");
    fs::create_directories(base);

    auto rootA = base;
    auto rootB = base;

    EXPECT_FALSE(validate_roots(rootA, rootB));

    fs::remove_all(base);
}

// Test 28
TEST(Roots, RejectsNestedDirectories) {
    const fs::path base = make_test_base("roots-nested");
    const fs::path a = base / "A";
    const fs::path nested = a / "nested";
    fs::create_directories(nested);

    auto rootA = a;
    auto rootB = nested;

    EXPECT_FALSE(validate_roots(rootA, rootB));

    fs::remove_all(base);
}

// Test 29
TEST(Roots, RejectsNonexistentDirectory) {
    const fs::path base = make_test_base("roots-missing");

    auto rootA = base / "missing";
    auto rootB = base / "B";

    EXPECT_FALSE(validate_roots(rootA, rootB));
}

// Test 30
TEST(Roots, RejectsFileAndDirectory) {
    const fs::path base = make_test_base("roots-file-test");
    const fs::path a = base / "A";
    const fs::path b = base / "B";
    fs::create_directories(a);
    fs::create_directories(b);

    auto rootA = a;
    auto rootB = b;

    {
        std::ofstream(rootA / "file.txt") << "file";
    }
    rootA /= "file.txt";

    EXPECT_FALSE(validate_roots(rootA, rootB));

    fs::remove_all(base);
}

// Test 31
TEST(SyncId, OrderInvariance) {
    const fs::path base = make_test_base("syncid-order-test");
    const fs::path a = base / "A";
    const fs::path b = base / "B";
    fs::create_directories(a);
    fs::create_directories(b);

    auto id1 = generate_sync_id(a, b, false);
    auto id2 = generate_sync_id(b, a, false);

    ASSERT_TRUE(id1.has_value());
    ASSERT_TRUE(id2.has_value());
    ASSERT_EQ(*id1, *id2);

    fs::remove_all(base);
}

// Test 32
TEST(SyncId, DistinctPairs) {
    const fs::path base = make_test_base("syncid-unique-test");
    const fs::path a = base / "A";
    const fs::path b = base / "B";
    const fs::path c = base / "C";
    fs::create_directories(a);
    fs::create_directories(b);
    fs::create_directories(c);

    auto id1 = generate_sync_id(a, b, false);
    auto id2 = generate_sync_id(a, c, false);

    ASSERT_TRUE(id1.has_value());
    ASSERT_TRUE(id2.has_value());
    ASSERT_NE(*id1, *id2);

    fs::remove_all(base);
}

// Test 33
TEST(SyncId, SymlinkEquivalence) {
    const fs::path base = make_test_base("syncid-symlink-test");
    const fs::path a = base / "A";
    const fs::path b = base / "B";
    fs::create_directories(a);
    fs::create_directories(b);

    fs::path link = base / "link.txt";
    fs::create_symlink(a, link);

    auto id1 = generate_sync_id(a, b, false);
    auto id2 = generate_sync_id(link, b, false);

    ASSERT_TRUE(id1.has_value());
    ASSERT_TRUE(id2.has_value());
    ASSERT_EQ(*id1, *id2);

    fs::remove_all(base);
}