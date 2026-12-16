#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "connection.h"
#include "hasher.h"
#include "network_ops.h"
#include "server_handler.h"

namespace fs = std::filesystem;

namespace {

void write_file(const fs::path& path, const std::string& content) {
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

class NetworkCommandsTest : public ::testing::Test {
protected:
    fs::path base_dir_;
    fs::path share_root_;
    fs::path local_root_;

    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        base_dir_ = fs::temp_directory_path() / ("filesync-net-" + std::to_string(::getpid()) + "-" + info->name());
        fs::remove_all(base_dir_);

        share_root_ = base_dir_ / "share";
        local_root_ = base_dir_ / "local";
        fs::create_directories(share_root_);
        fs::create_directories(local_root_);
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(base_dir_, ec);
    }
};

// Test 1
TEST_F(NetworkCommandsTest, ListEmptyDirectory) {
    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    std::expected<Snapshot, std::string> snap;
    {
        Connection client_conn(fds[1]);
        snap = list_file(client_conn);
    }
    server.join();

    ASSERT_TRUE(server_ok);
    ASSERT_TRUE(snap.has_value());
    EXPECT_TRUE(snap->files.empty());
}

// Test 2
TEST_F(NetworkCommandsTest, ListPopulatedDirectory) {
    write_file(share_root_ / "a.txt", "hello");
    write_file(share_root_ / "sub/b.txt", "world!");

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    std::expected<Snapshot, std::string> snap;
    {
        Connection client_conn(fds[1]);
        snap = list_file(client_conn);
    }
    server.join();

    ASSERT_TRUE(server_ok);
    ASSERT_TRUE(snap.has_value());
    ASSERT_EQ(snap->files.size(), 2u);
    EXPECT_EQ(snap->files.at("a.txt").size, 5u);
    EXPECT_EQ(snap->files.at("sub/b.txt").size, 6u);
}

// Test 3
TEST_F(NetworkCommandsTest, HashExistingFile) {
    write_file(share_root_ / "doc.txt", "hash-test-data");
    auto expected = hash_file(share_root_ / "doc.txt");
    ASSERT_TRUE(expected.has_value());

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    std::optional<std::string> got;
    {
        Connection client_conn(fds[1]);
        got = get_hash(client_conn, "doc.txt");
    }
    server.join();

    EXPECT_TRUE(server_ok);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(*got, *expected);
}

// Test 4
TEST_F(NetworkCommandsTest, HashRejectsTraversal) {
    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    std::optional<std::string> got;
    {
        Connection client_conn(fds[1]);
        got = get_hash(client_conn, "../outside.txt");
    }
    server.join();

    EXPECT_TRUE(server_ok);
    EXPECT_FALSE(got.has_value());
}

// Test 5
TEST_F(NetworkCommandsTest, GetPreservesContentAndTimestamp) {
    const std::string payload = "transfer-me-over-socket";
    fs::path remote_file = share_root_ / "nested/note.txt";
    write_file(remote_file, payload);

    std::error_code ec;
    auto expected_time = fs::last_write_time(remote_file, ec);
    ASSERT_FALSE(ec);

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    bool client_ok = false;
    {
        Connection client_conn(fds[1]);
        client_ok = get_file(client_conn, local_root_, "nested/note.txt");
    }
    server.join();

    EXPECT_TRUE(client_ok);
    EXPECT_TRUE(server_ok);

    fs::path downloaded = local_root_ / "nested/note.txt";
    ASSERT_TRUE(fs::exists(downloaded));
    EXPECT_EQ(read_file(downloaded), payload);
    EXPECT_EQ(fs::last_write_time(downloaded, ec), expected_time);
    EXPECT_FALSE(fs::exists(local_root_ / "nested/.filesync-note.txt.tmp"));
}

// Test 6
TEST_F(NetworkCommandsTest, PutNewNestedFilePreservesContentAndTimestamp) {
    const std::string payload = "upload-nested-content";
    fs::path local_file = local_root_ / "dir1/dir2/upload.txt";
    write_file(local_file, payload);

    std::error_code ec;
    auto expected_time = fs::last_write_time(local_file, ec);
    ASSERT_FALSE(ec);

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    bool client_ok = false;
    {
        Connection client_conn(fds[1]);
        client_ok = put_file(client_conn, local_root_, "dir1/dir2/upload.txt");
    }
    server.join();

    EXPECT_TRUE(client_ok);
    EXPECT_TRUE(server_ok);

    fs::path uploaded = share_root_ / "dir1/dir2/upload.txt";
    ASSERT_TRUE(fs::exists(uploaded));
    EXPECT_EQ(read_file(uploaded), payload);
    EXPECT_EQ(fs::last_write_time(uploaded, ec), expected_time);
    EXPECT_FALSE(fs::exists(share_root_ / "dir1/dir2/.filesync-upload.txt.tmp"));
}

// Test 7
TEST_F(NetworkCommandsTest, PutRejectsTraversal) {
    // Place evil.txt in base_dir_ so (local_root_ / "../evil.txt") exists on the client
    // and actually reaches the server's path check.
    write_file(base_dir_ / "evil.txt", "bad");

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    bool client_ok = false;
    {
        Connection client_conn(fds[1]);
        client_ok = put_file(client_conn, local_root_, "../evil.txt");
    }
    server.join();

    EXPECT_FALSE(client_ok);
    EXPECT_TRUE(server_ok);
}

// Test 8
TEST_F(NetworkCommandsTest, DeleteExistingFile) {
    fs::path target = share_root_ / "temp.txt";
    write_file(target, "bye");
    ASSERT_TRUE(fs::exists(target));

    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    bool client_ok = false;
    {
        Connection client_conn(fds[1]);
        client_ok = delete_remote_file(client_conn, "temp.txt");
    }
    server.join();

    EXPECT_TRUE(client_ok);
    EXPECT_TRUE(server_ok);
    EXPECT_FALSE(fs::exists(target));
}

// Test 9
TEST_F(NetworkCommandsTest, DeleteRejectsMissingFile) {
    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);

    bool server_ok = false;
    bool clean_exit = false;
    std::thread server([&]() {
        Connection server_conn(fds[0]);
        server_ok = handle_client_request(server_conn, share_root_, clean_exit);
    });

    bool client_ok = false;
    {
        Connection client_conn(fds[1]);
        client_ok = delete_remote_file(client_conn, "does-not-exist.txt");
    }
    server.join();

    EXPECT_FALSE(client_ok);
    EXPECT_TRUE(server_ok);
}