#include <gtest/gtest.h>
#include <roots.h>
#include <fstream>

// Test 1
TEST(RootsTest, ResolveSimpleFilename) {
    const auto root = fs::temp_directory_path() / "filesync-roots-valid1";

    fs::remove_all(root);
    fs::create_directories(root);

    {
        std::ofstream(root / "file.txt") << "file";
    }

    ASSERT_EQ(resolve_shared_path(root, "file.txt"), root / "file.txt");
    fs::remove_all(root);
}

// Test 2
TEST(RootsTest, ResolveNestedFilename) {
    const auto root = fs::temp_directory_path() / "filesync_roots-valid2";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    {
        std::ofstream(root / "A/file.txt") << "file";
    }

    ASSERT_EQ(resolve_shared_path(root, "A/file.txt"), fs::canonical(root / "A/file.txt"));
    fs::remove_all(root);
}

// Test 3
TEST(RootsTest, RejectAbsolutePath) {
    const auto root = fs::temp_directory_path() / "filesync-roots-invalid3";

    fs::remove_all(root);
    fs::create_directories(root);

    {
        std::ofstream(root / "file.txt") << "file";
    }

    ASSERT_EQ(resolve_shared_path(root, root / "file.txt"), std::nullopt);
    fs::remove_all(root);
}

// Test 4
TEST(RootsTest, RejectDoubleDotPath) {
    const auto root = fs::temp_directory_path() / "filesync_roots-invalid4";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    {
        std::ofstream(root / "file.txt") << "file";
    }

    ASSERT_EQ(resolve_shared_path(root / "A", "../file.txt"), std::nullopt);
    fs::remove_all(root);
}

// Test 5
TEST(RootsTest, RejectMissingFile) {
    const auto root = fs::temp_directory_path() / "filesync-roots_invalid5";

    fs::remove_all(root);
    fs::create_directories(root);

    ASSERT_EQ(resolve_shared_path(root, "file.txt"), std::nullopt);
    fs::remove_all(root);
}

// Test 6
TEST(RootsTest, RejectDirectory) {
    const auto root = fs::temp_directory_path() / "filesync_root6";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    ASSERT_EQ(resolve_shared_path(root, "A"), std::nullopt);
    fs::remove_all(root);
}

// Test 7
TEST(RootsTest, RejectSymlinkPointingOutsideRoot) {
    const auto root = fs::temp_directory_path() / "filesync-root7";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    fs::path target = root / "target.txt";
    fs::path link = root / "A/link.txt";
    std::ofstream(target) << "hello";
    
    std::error_code ec;
    fs::create_symlink(target, link, ec);
    ASSERT_FALSE(ec);

    ASSERT_EQ(resolve_shared_path(root / "A", "link.txt"), std::nullopt);
    fs::remove_all(root);
}

// Test 8
TEST(RootsTest, ResolveSimpleFilenameNew) {
    const auto root = fs::temp_directory_path() / "filesync-roots-valid8";

    fs::remove_all(root);
    fs::create_directories(root);

    ASSERT_EQ(resolve_shared_path(root, "file.txt", true), fs::canonical(root) / "file.txt");
    fs::remove_all(root);
}

// Test 9
TEST(RootsTest, ResolveNestedFilenameNew) {
    const auto root = fs::temp_directory_path() / "filesync_roots-valid9";

    fs::remove_all(root);
    fs::create_directories(root);

    ASSERT_EQ(resolve_shared_path(root, "A/file.txt", true), fs::weakly_canonical(root / "A/file.txt"));
    fs::remove_all(root);
}

// Test 10
TEST(RootsTest, RejectAbsolutePathNew) {
    const auto root = fs::temp_directory_path() / "filesync-roots-invalid10";

    fs::remove_all(root);
    fs::create_directories(root);

    ASSERT_EQ(resolve_shared_path(root, root / "file.txt", true), std::nullopt);
    fs::remove_all(root);
}

// Test 11
TEST(RootsTest, RejectDoubleDotPathNew) {
    const auto root = fs::temp_directory_path() / "filesync_roots-invalid11";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    ASSERT_EQ(resolve_shared_path(root / "A", "../file.txt", true), std::nullopt);
    fs::remove_all(root);
}

// Test 12
TEST(RootsTest, ResolveOldFileNew) {
    const auto root = fs::temp_directory_path() / "filesync-roots_valid12";

    fs::remove_all(root);
    fs::create_directories(root);

    {
        std::ofstream(root / "file.txt") << "file";
    }

    ASSERT_EQ(resolve_shared_path(root, "file.txt", true), root / "file.txt");
    fs::remove_all(root);
}

// Test 13
TEST(RootsTest, RejectDirectoryNew) {
    const auto root = fs::temp_directory_path() / "filesync_root13";

    fs::remove_all(root);
    fs::create_directories(root / "A");

    auto check = check_path_type(root, "A");
    ASSERT_TRUE(!check);
    EXPECT_EQ(check.error().type, Type::DIR);
    fs::remove_all(root);
}

// Test 14
TEST(RootsTest, RejectSymlinkPointingOutsideRootNew) {
    const auto root = fs::temp_directory_path() / "filesync-root14";

    fs::remove_all(root);
    fs::create_directories(root / "A");
    fs::create_directories(root / "C");

    fs::path target = root / "C";
    fs::path link = root / "A/B";
    
    std::error_code ec;
    fs::create_symlink(target, link, ec);
    ASSERT_FALSE(ec);

    ASSERT_EQ(resolve_shared_path(root / "A", "B/file.txt", true), std::nullopt);
    fs::remove_all(root);
}

// Test 15
TEST(RootsTest, RejectSymlinkPointingInsideRootNew) {
    const auto root = fs::temp_directory_path() / "filesync-root15";

    fs::remove_all(root);
    fs::create_directories(root / "A");
    fs::create_directories(root / "C");

    fs::path target = root / "C";
    fs::path link = root / "A/B";
    
    std::error_code ec;
    fs::create_symlink(target, link, ec);
    ASSERT_FALSE(ec);

    ASSERT_EQ(resolve_shared_path(root , "A/B/file.txt", true), std::nullopt);
    fs::remove_all(root);
}