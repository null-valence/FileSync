#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <iostream>
#include <vector>
#include <expected>
#include <unordered_set>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <sstream>

#include "connection.h"
#include "network_ops.h"
#include "server_handler.h"
#include "state.h"
#include "sync.h"

namespace fs = std::filesystem;

namespace {

void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

std::string read_file(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>()};
}

class RemoteSyncFixture : public ::testing::Test {
protected:
    fs::path base_, local_, remote_;

    void SetUp() override {
        base_ = fs::temp_directory_path() / ("fs_remote_test_" + std::to_string(::getpid()));
        fs::remove_all(base_);
        local_ = base_ / "local";
        remote_ = base_ / "remote";
        fs::create_directories(local_);
        fs::create_directories(remote_);
        setenv("XDG_STATE_HOME", (base_ / "state").c_str(), 1);
    }    

    void TearDown() override {
        unsetenv("XDG_STATE_HOME");
        // fs::remove_all(base_);
    }    

    void sync_once() {
        int sv[2]{-1, -1};
        ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);

        std::thread server([remote = remote_, fd = sv[1]]() {
            Connection conn(fd);
            bool clean_exit = false;
            while (handle_client_request(conn, remote, clean_exit)) {}
        });

        {
            Connection client(sv[0]);
            auto entries = list_file(client);
            ASSERT_TRUE(entries.has_value());

            auto local_snap = scan_single_directory(local_);
            ASSERT_TRUE(local_snap.has_value());

            const char* xdg_state = std::getenv("XDG_STATE_HOME");
            ASSERT_NE(xdg_state, nullptr);
            const fs::path state_dir = fs::weakly_canonical(xdg_state) / "filesync";

            auto sync_id = generate_sync_id(local_, fs::path("remote:") / remote_, true);
            ASSERT_TRUE(sync_id.has_value());

            const fs::path state_path = state_dir / (*sync_id + ".state");
            SyncState state;
            if (fs::exists(state_path)) {
                auto loaded = load_state(state_path);
                ASSERT_TRUE(loaded.has_value());
                state = *loaded;
            }

            SyncPlanResult result = plan_sync(*local_snap, *entries, state, local_, remote_, &client);
            ASSERT_TRUE(result.has_value());

            std::unordered_set<std::string> skipped_conflicts;
            if (!result->conflicts.empty()) {
                std::cout << "Conflicts detected:\n";
                skipped_conflicts = resolve_conflict(*result);
            }

            const auto& plan = *result;
            std::expected<void, SyncError> execute_result =
                execute_remote_sync(plan.actions, local_, remote_, client);
            ASSERT_TRUE(execute_result.has_value());

            std::expected<Snapshot, std::string> final_snapshot = scan_single_directory(local_);
            ASSERT_TRUE(final_snapshot.has_value());

            auto state_result = build_state(skipped_conflicts, state, *final_snapshot, local_);
            ASSERT_TRUE(state_result.has_value());

            fs::create_directories(state_dir);
            auto save_result = save_state(state_path, *state_result);
            EXPECT_TRUE(save_result.has_value());
        }

        server.join();
    }
};

class CinRedirect {
private:
    std::istringstream stream_;
    std::streambuf* old_buf_;

public:
    explicit CinRedirect(const std::string& input)
        : stream_(input), old_buf_(std::cin.rdbuf(stream_.rdbuf())) {}

    ~CinRedirect() {
        std::cin.rdbuf(old_buf_);
    }

    CinRedirect(const CinRedirect&) = delete;
    CinRedirect& operator=(const CinRedirect&) = delete;
};

}  // namespace

// Test 1
TEST_F(RemoteSyncFixture, CopiesFilesBothWaysAndStaysIdempotent) {
    write_file(local_ / "a.txt", "from A\n");
    write_file(remote_ / "b.txt", "from B\n");

    sync_once();
    EXPECT_EQ(read_file(remote_ / "a.txt"), "from A\n");
    EXPECT_EQ(read_file(local_ / "b.txt"), "from B\n");

    // Second pass is a no-op.
    sync_once();
    EXPECT_EQ(read_file(remote_ / "a.txt"), "from A\n");
    EXPECT_EQ(read_file(local_ / "b.txt"), "from B\n");
}

// Test 2
TEST_F(RemoteSyncFixture, RejectsTraversalPath) {
    int sv[2];
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);

    bool clean_exit = false;
    std::thread server([remote = remote_, fd = sv[1], &clean_exit]() {
        Connection conn(fd);
        while (handle_client_request(conn, remote, clean_exit)) {}
    });

    {
        Connection client(sv[0]);
        EXPECT_FALSE(get_file(client, "../outside.txt", local_ / "out.txt"));
        EXPECT_FALSE(fs::exists(local_ / "out.txt"));
    }

    server.join();
}

// Test 3
TEST_F(RemoteSyncFixture, Update) {
    {
        write_file(local_ / "local_file.txt", "locally");
        write_file(remote_ / "remote_file.txt", "remotely");
    }

    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(read_file(remote_ / "local_file.txt"), "locally");
    EXPECT_EQ(read_file(local_ / "remote_file.txt"), "remotely");

    {
        write_file(local_ / "local_file.txt", "changed");
    }

    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(read_file(remote_ / "local_file.txt"), "changed");
}

// Test 4
TEST_F(RemoteSyncFixture, Deletions) {
    {
        write_file(local_ / "local_file.txt", "locally");
        write_file(remote_ / "remote_file.txt", "remotely");
    }

    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(read_file(remote_ / "local_file.txt"), "locally");
    EXPECT_EQ(read_file(local_ / "remote_file.txt"), "remotely");

    {
        std::error_code ec;
        fs::remove(remote_ / "remote_file.txt", ec);
        ASSERT_FALSE(ec);
    }

    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_FALSE(fs::exists(local_ / "remote_file.txt"));
}

// Test 5
TEST_F(RemoteSyncFixture, NestedSubdirectories) {
    fs::path subdir1 = "sub/dir";
    fs::path subdir2 = "sub2/dir2/sub3";
    fs::create_directories(local_ / subdir1);
    fs::create_directories(remote_ / subdir2);

    {
        write_file(local_ / subdir1 / "local_file.txt", "locally");
        write_file(remote_ / subdir2 / "remote_file.txt", "remotely");
    }

    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(read_file(remote_ / subdir1 / "local_file.txt"), "locally");
    EXPECT_EQ(read_file(local_ / subdir2 / "remote_file.txt"), "remotely");
}

// Test 6
TEST_F(RemoteSyncFixture, EmptyBinaryBytes) {
    const std::string local_message("A\0B\nC", 5);
    const std::string remote_message("P\0Q\nR\tS", 7);

    write_file(local_ / "local_file.txt", local_message);
    write_file(remote_ / "remote_file.txt", remote_message);
    write_file(local_ / "empty.bin", "");

    sync_once();
    ASSERT_FALSE(HasFatalFailure());

    EXPECT_EQ(read_file(remote_ / "local_file.txt"), local_message);
    EXPECT_EQ(read_file(local_ / "remote_file.txt"), remote_message);
    ASSERT_TRUE(fs::exists(remote_ / "empty.bin"));
    EXPECT_EQ(read_file(remote_ / "empty.bin"), "");
}

// Test 7
TEST_F(RemoteSyncFixture, ConflictResolutionChooseLocal) {
    write_file(local_ / "shared.txt", "base\n");
    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(read_file(remote_ / "shared.txt"), "base\n");

    write_file(local_ / "shared.txt", "local-version\n");
    write_file(remote_ / "shared.txt", "remote-version\n");
    auto now = fs::last_write_time(local_ / "shared.txt");
    fs::last_write_time(local_ / "shared.txt", now + std::chrono::seconds(2));
    fs::last_write_time(remote_ / "shared.txt", now + std::chrono::seconds(2));

    {
        CinRedirect cin_guard("A\n");
        sync_once();
    }
    ASSERT_FALSE(HasFatalFailure());

    EXPECT_EQ(read_file(local_ / "shared.txt"), "local-version\n");
    EXPECT_EQ(read_file(remote_ / "shared.txt"), "local-version\n");
}

// Test 8
TEST_F(RemoteSyncFixture, ConflictResolutionChooseRemote) {
    write_file(remote_ / "shared.txt", "base\n");
    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(read_file(local_ / "shared.txt"), "base\n");

    write_file(local_ / "shared.txt", "local-version\n");
    write_file(remote_ / "shared.txt", "remote-version\n");
    auto now = fs::last_write_time(local_ / "shared.txt");
    fs::last_write_time(local_ / "shared.txt", now + std::chrono::seconds(2));
    fs::last_write_time(remote_ / "shared.txt", now + std::chrono::seconds(2));

    {
        CinRedirect cin_guard("B\n");
        sync_once();
    }
    ASSERT_FALSE(HasFatalFailure());

    EXPECT_EQ(read_file(local_ / "shared.txt"), "remote-version\n");
    EXPECT_EQ(read_file(remote_ / "shared.txt"), "remote-version\n");
}

// Test 9
TEST_F(RemoteSyncFixture, ConflictResolutionChooseSkip) {
    write_file(remote_ / "shared.txt", "base\n");
    sync_once();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(read_file(local_ / "shared.txt"), "base\n");

    write_file(local_ / "shared.txt", "local-version\n");
    write_file(remote_ / "shared.txt", "remote-version\n");
    auto now = fs::last_write_time(local_ / "shared.txt");
    fs::last_write_time(local_ / "shared.txt", now + std::chrono::seconds(2));
    fs::last_write_time(remote_ / "shared.txt", now + std::chrono::seconds(2));

    {
        CinRedirect cin_guard("S\n");
        sync_once();
    }
    ASSERT_FALSE(HasFatalFailure());

    EXPECT_EQ(read_file(local_ / "shared.txt"), "local-version\n");
    EXPECT_EQ(read_file(remote_ / "shared.txt"), "remote-version\n");
}

// Test 10
TEST_F(RemoteSyncFixture, PutRejectsEmptyRemoteDirectory) {
    write_file(local_ / "x", "local file");
    fs::create_directories(remote_ / "x");

    int sv[2]{-1, -1};
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);

    bool clean_exit = false;
    std::thread server([remote = remote_, fd = sv[1], &clean_exit]() {
        Connection conn(fd);
        while (handle_client_request(conn, remote, clean_exit)) {}
    });

    std::expected<void, SyncError> result;
    bool ended_cleanly = false;
    std::string err;
    {
        Connection client(sv[0]);
        const std::vector<SyncAction> actions{
            {ActionType::Copy, SyncDirection::AtoB, "x"}
        };

        testing::internal::CaptureStderr();
        result = execute_remote_sync(actions, local_, remote_, client);
        err = testing::internal::GetCapturedStderr();
        ended_cleanly = end_tcp(client);
    }

    server.join();

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), SyncError::FilesystemError);
    EXPECT_TRUE(ended_cleanly);
    EXPECT_TRUE(clean_exit);
    EXPECT_TRUE(fs::is_directory(remote_ / "x"));
    EXPECT_TRUE(fs::is_regular_file(local_ / "x"));
    EXPECT_EQ(read_file(local_ / "x"), "local file");

    std::ostringstream expected_remote;
    expected_remote << remote_ << ": Directory";
    std::ostringstream expected_local;
    expected_local << local_ << ": Regular file";

    EXPECT_NE(err.find("File type conflict detected"), std::string::npos);
    EXPECT_NE(err.find("Path: x"), std::string::npos);
    EXPECT_NE(err.find(expected_remote.str()), std::string::npos);
    EXPECT_NE(err.find(expected_local.str()), std::string::npos);
}