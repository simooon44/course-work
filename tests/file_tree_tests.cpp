#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "file_tree.hpp"
#include "temp_directory.hpp"

namespace {

namespace fs = std::filesystem;
using Value = FileTree::Value;
using Values = std::vector<Value>;

static_assert(std::is_base_of_v<std::fstream, FileTree>);

void expect(bool condition, std::string_view message) {
    EXPECT_TRUE(condition) << message;
}

template <typename Error, typename Action>
void expect_error(Action action, std::string_view message) {
    EXPECT_THROW(action(), Error) << message;
}

std::uint64_t disk_field(const fs::path& path, std::streamoff offset,
                         int width) {
    std::ifstream input(path, std::ios::binary);
    input.seekg(offset);
    std::uint64_t value = 0;
    for (int i = 0; i < width; ++i) {
        const int byte = input.get();
        if (byte == std::char_traits<char>::eof()) {
            throw std::runtime_error("Cannot read disk field");
        }
        value |= static_cast<std::uint64_t>(byte) << (8 * i);
    }
    return value;
}

void set_disk_field(const fs::path& path, std::streamoff offset, int width,
                    std::uint64_t value) {
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(offset);
    for (int i = 0; i < width; ++i) {
        file.put(static_cast<char>(value & 0xff));
        value >>= 8;
    }
    file.close();
    expect(file.good(), "Cannot prepare invalid file");
}

void populate(FileTree& tree, const fs::path& path,
              std::initializer_list<Value> values) {
    tree.create(path);
    for (Value value : values) {
        tree.insert(value);
    }
}

void expect_tree(FileTree& tree, const Values& values, std::uint64_t nodes) {
    expect(tree.in_order() == values, "Wrong in-order traversal");
    expect(tree.value_count() == values.size(), "Wrong value count");
    expect(tree.node_count() == nodes, "Wrong node count");
}

TEST(FileTreeTest, EmptyTreeAndExistingFileProtection) {
    const TempDirectory temporary;
    const auto& directory = temporary.get();
    FileTree tree;
    expect_error<std::logic_error>([&] { tree.count(5); },
                                   "Search without an open file");
    const auto empty = directory / "empty.bin";
    tree.create(empty);
    expect(tree.count(5) == 0 && !tree.erase(5),
           "Search or erase in an empty tree");
    expect_tree(tree, {}, 0);
    expect(tree.inspect().empty(), "Empty inspection");
    tree.close();
    expect(fs::file_size(empty) == 8 && disk_field(empty, 0, 8) == 0,
           "Empty file header");
    tree.open(empty);
    expect_tree(tree, {}, 0);
    tree.close();

    const auto protected_path = directory / "existing.bin";
    std::ofstream(protected_path, std::ios::binary) << "KEEP";
    expect_error<std::ios_base::failure>([&] { tree.create(protected_path); },
                                         "Existing file overwritten");
    expect(fs::file_size(protected_path) == 4 &&
               disk_field(protected_path, 0, 4) == 0x5045454b,
           "Existing file was changed");
    tree.open(empty);
    expect_tree(tree, {}, 0);
    tree.close();
}

TEST(FileTreeTest, GrowthAndReopen) {
    const TempDirectory temporary;
    const auto path = temporary.get() / "growth.bin";
    FileTree tree;
    populate(tree, path, {5, 2, -5, -1, 18, 21});
    expect(disk_field(path, 0, 8) == 8 && disk_field(path, 8, 8) == 40 &&
               disk_field(path, 16, 8) == 72 && fs::file_size(path) == 104,
           "Initial offsets");
    tree.insert(9);
    expect(disk_field(path, 0, 8) == 104 && disk_field(path, 104, 8) == 40 &&
               disk_field(path, 112, 8) == 72 && fs::file_size(path) == 144,
           "Root relocation");
    expect(disk_field(path, 120, 4) == 3 && disk_field(path, 124, 4) == 4 &&
               disk_field(path, 140, 4) == 0,
           "Root count, capacity or padding");
    expect(disk_field(path, 64, 4) == 0xfffffffb, "Little-endian signed value");

    tree.insert(22);
    expect(disk_field(path, 112, 8) == 144 && fs::file_size(path) == 184,
           "Child relocation");
    expect(disk_field(path, 88, 4) == 2 && disk_field(path, 160, 4) == 3 &&
               disk_field(path, 164, 4) == 4,
           "Old and new child records");
    tree.close();
    tree.open(path);
    expect_tree(tree, {-5, -1, 2, 5, 9, 18, 21, 22}, 3);
    const auto nodes = tree.inspect();
    ASSERT_EQ(nodes.size(), 3u);
    expect(nodes[0].offset == 104 && nodes[0].left == 40 &&
               nodes[0].right == 144 && nodes[1].offset == 40 &&
               nodes[2].offset == 144,
           "Reopened tree structure");
    expect(nodes[0].values == Values{2, 5, 9} &&
               nodes[2].values == Values{18, 21, 22} && nodes[2].capacity == 4,
           "Reopened node contents");
}

TEST(FileTreeTest, DuplicatesAndInt32Limits) {
    const TempDirectory temporary;
    const auto& directory = temporary.get();
    FileTree tree;
    const auto duplicates = directory / "duplicates.bin";
    populate(tree, duplicates, {5, 5, 5});
    expect(tree.count(5) == 3 && tree.count(4) == 0 && !tree.erase(4),
           "Duplicate search");
    expect(tree.erase(5) && tree.count(5) == 2, "Erase a single duplicate");
    expect_tree(tree, {5, 5}, 1);
    const auto duplicate_nodes = tree.inspect();
    ASSERT_EQ(duplicate_nodes.size(), 1u);
    const auto& node = duplicate_nodes.front();
    expect(
        node.capacity == 4 && disk_field(duplicates, node.offset + 32, 4) == 0,
        "Erase retains capacity and zeroes the freed cell");
    tree.insert(9);
    tree.insert(5);
    for (const Value missing : {4, 7, 10}) {
        EXPECT_EQ(tree.count(missing), 0u) << missing;
        EXPECT_FALSE(tree.erase(missing)) << missing;
    }
    EXPECT_EQ(tree.count(5), 3u);
    expect_tree(tree, {5, 5, 5, 9}, 1);
    tree.close();

    constexpr auto low = std::numeric_limits<Value>::min();
    constexpr auto high = std::numeric_limits<Value>::max();
    const auto edges = directory / "edges.bin";
    populate(tree, edges, {-17, -16, -1, 0, 15, 16, low, high});
    tree.close();
    tree.open(edges);
    expect_tree(tree, {low, -17, -16, -1, 0, 15, 16, high}, 6);
    expect(tree.count(low) == 1 && tree.count(high) == 1,
           "Search for int32 limits");
    tree.insert(low);
    tree.insert(high);
    EXPECT_EQ(tree.count(low), 2u);
    EXPECT_EQ(tree.count(high), 2u);
    EXPECT_EQ(tree.count(low + 1), 0u);
    EXPECT_EQ(tree.count(high - 1), 0u);
    EXPECT_TRUE(tree.erase(low));
    EXPECT_TRUE(tree.erase(high));
    expect_tree(tree, {low, -17, -16, -1, 0, 15, 16, high}, 6);
    const auto nodes = tree.inspect();
    expect(std::any_of(nodes.begin(), nodes.end(),
                       [](const auto& entry) {
                           return entry.values == Values{-16, -1};
                       }) &&
               std::any_of(nodes.begin(), nodes.end(),
                           [](const auto& entry) {
                               return entry.values == Values{0, 15};
                           }),
           "Bucket boundary grouping");
}

TEST(FileTreeTest, Deletion) {
    const TempDirectory temporary;
    const auto& directory = temporary.get();
    FileTree tree;
    const auto path = directory / "delete.bin";
    populate(tree, path, {0, -16, 16});
    expect(tree.erase(-16) && disk_field(path, 8, 8) == 0, "Erase leaf");
    expect_tree(tree, {0, 16}, 2);
    expect(tree.erase(0) && disk_field(path, 0, 8) == 72,
           "Erase root with one child");
    expect_tree(tree, {16}, 1);
    expect(tree.erase(16) && disk_field(path, 0, 8) == 0,
           "Erase the last node");
    tree.close();
    tree.open(path);
    expect_tree(tree, {}, 0);
    tree.close();

    const auto direct = directory / "direct.bin";
    populate(tree, direct, {0, -16, 16, 32});
    expect(tree.erase(0), "Erase root with direct successor");
    tree.close();
    tree.open(direct);
    expect_tree(tree, {-16, 16, 32}, 3);
    const auto nodes = tree.inspect();
    ASSERT_FALSE(nodes.empty());
    expect(nodes.front().offset == 72, "Direct successor promoted");
    tree.close();

    const auto deep = directory / "deep.bin";
    populate(tree, deep, {0, -16, 48, 16, 32});
    expect(tree.erase(0), "Erase root with deep successor");
    tree.close();
    tree.open(deep);
    expect_tree(tree, {-16, 16, 32, 48}, 4);
    expect(disk_field(deep, 0, 8) == 104 && disk_field(deep, 72, 8) == 136,
           "Deep successor promoted and its right child reattached");
}

TEST(FileTreeTest, RejectInvalidFiles) {
    const TempDirectory temporary;
    const auto& directory = temporary.get();
    FileTree tree;
    const auto original = directory / "valid.bin";
    populate(tree, original, {32, 0, 48, 16, 17});
    tree.close();

    const auto reject = [&](const fs::path& path) {
        expect_error<std::runtime_error>([&] { tree.open(path); },
                                         "Accepted invalid tree file");
        expect(!tree.is_open(), "File still open after failed validation");
    };
    const auto invalid = directory / "invalid.bin";
    const auto corrupt = [&](std::streamoff offset, int width,
                             std::uint64_t value) {
        fs::copy_file(original, invalid, fs::copy_options::overwrite_existing);
        set_disk_field(invalid, offset, width, value);
        reject(invalid);
    };
    corrupt(0, 8, 7);      // Root before records.
    corrupt(8, 8, 10000);  // Child beyond EOF.
    corrupt(8, 8, 64);     // Child points into an array.
    corrupt(8, 8, 8);      // Cycle at the root.
    corrupt(16, 8, 40);    // Two links to the same child.
    corrupt(24, 4, 0);     // Empty live node.
    corrupt(24, 4, 3);     // Count exceeds capacity.
    corrupt(28, 4,
            std::numeric_limits<std::uint32_t>::max());  // Capacity exceeds
                                                         // file length.
    corrupt(128, 4, 18);  // Values go down within one bucket.
    corrupt(132, 4, 32);  // Two buckets in one node.
    fs::copy_file(original, invalid, fs::copy_options::overwrite_existing);
    set_disk_field(invalid, 128, 4, 64);
    set_disk_field(invalid, 132, 4, 65);
    reject(invalid);  // Locally ordered, outside root's left bound.
    fs::copy_file(original, invalid, fs::copy_options::overwrite_existing);
    fs::resize_file(invalid, fs::file_size(invalid) - 1);
    reject(invalid);
    fs::resize_file(invalid, 7);
    reject(invalid);
    tree.open(original);
    expect_tree(tree, {0, 16, 17, 32, 48}, 4);
}

TEST(FileTreeTest, MixedOperationsAndReopen) {
    const TempDirectory temporary;
    const auto path = temporary.get() / "mixed.bin";
    FileTree tree;
    tree.create(path);
    std::multiset<Value> reference;
    std::mt19937 random(7505);
    for (int step = 0; step < 1000; ++step) {
        const Value value = static_cast<Value>(random() % 193) - 96;
        switch (random() % 3) {
            case 0:
                tree.insert(value);
                reference.insert(value);
                break;
            case 1: {
                const auto found = reference.find(value);
                expect(tree.erase(value) == (found != reference.end()),
                       "Mixed erase result");
                if (found != reference.end()) {
                    reference.erase(found);
                }
                break;
            }
            default:
                expect(tree.count(value) == reference.count(value),
                       "Mixed search result");
                break;
        }
        if ((step + 1) % 25 == 0) {
            tree.close();
            tree.open(path);
            expect(
                tree.in_order() == Values(reference.begin(), reference.end()),
                "Mixed traversal");
            expect(tree.value_count() == reference.size(), "Mixed value count");
        }
    }
}

}  // namespace
