#include "file_tree.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace {

using Offset = FileTree::Offset;
using Value = FileTree::Value;

constexpr Offset root_size = 8;
constexpr Offset right_field = 8;
constexpr Offset header_size = 24;
constexpr Offset cell_size = 4;
constexpr std::uint32_t initial_capacity = 2;
constexpr Offset max_file_size = std::numeric_limits<std::streamoff>::max();

Offset record_size(std::uint32_t capacity) {
    return header_size + cell_size * capacity;
}

Value bucket(Value value) {
    constexpr Value width = 16;
    return value / width - (value % width < 0);
}

enum class Boundary { at_least, greater };

std::size_t boundary_index(const std::vector<Value>& values, Value value,
                           Boundary boundary) {
    std::size_t left = 0;
    std::size_t right = values.size();
    while (left < right) {
        const std::size_t middle = left + (right - left) / 2;
        if (values[middle] < value ||
            (boundary == Boundary::greater && values[middle] == value)) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }
    return left;
}

template <typename UInt>
UInt read_le(std::istream& stream) {
    std::array<unsigned char, sizeof(UInt)> bytes{};
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        throw std::ios_base::failure("Cannot read tree file");
    }
    UInt value = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        value |= static_cast<UInt>(bytes[i]) << (8 * i);
    }
    return value;
}

template <typename UInt>
void write_le(std::ostream& stream, UInt value) {
    std::array<unsigned char, sizeof(UInt)> bytes{};
    for (auto& byte : bytes) {
        byte = static_cast<unsigned char>(value & 0xff);
        value >>= 8;
    }
    if (!stream.write(reinterpret_cast<const char*>(bytes.data()),
                      bytes.size())) {
        throw std::ios_base::failure("Cannot write tree file");
    }
}

Value read_value(std::istream& stream) {
    const auto bits = read_le<std::uint32_t>(stream);
    if (bits <= std::numeric_limits<Value>::max()) {
        return static_cast<Value>(bits);
    }
    constexpr auto modulus = std::int64_t{1} << 32;
    return static_cast<Value>(std::int64_t{bits} - modulus);
}

void create_empty_file(const std::filesystem::path& path) {
    const std::array<char, root_size> root{};
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                    CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        throw std::ios_base::failure(
            "Cannot create a new tree file",
            {static_cast<int>(GetLastError()), std::system_category()});
    }
    DWORD written = 0;
    const bool success =
        WriteFile(file, root.data(), static_cast<DWORD>(root.size()), &written,
                  nullptr) != 0;
    const DWORD write_error = success ? ERROR_WRITE_FAULT : GetLastError();
    const bool closed = CloseHandle(file) != 0;
    if (!success || written != root.size()) {
        throw std::ios_base::failure(
            "Cannot write the empty root field",
            {static_cast<int>(write_error), std::system_category()});
    }
    if (!closed) {
        throw std::ios_base::failure(
            "Cannot close the new tree file",
            {static_cast<int>(GetLastError()), std::system_category()});
    }
#else
    const int file = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (file == -1) {
        throw std::ios_base::failure("Cannot create a new tree file",
                                     {errno, std::generic_category()});
    }
    ssize_t written;
    do {
        written = ::write(file, root.data(), root.size());
    } while (written == -1 && errno == EINTR);
    const int write_error = written == -1 ? errno : EIO;
    const int close_error = ::close(file) == -1 ? errno : 0;
    if (written != static_cast<ssize_t>(root.size())) {
        throw std::ios_base::failure("Cannot write the empty root field",
                                     {write_error, std::generic_category()});
    }
    if (close_error != 0) {
        throw std::ios_base::failure("Cannot close the new tree file",
                                     {close_error, std::generic_category()});
    }
#endif
}

}  // namespace

void FileTree::create(const std::filesystem::path& path) {
    require_closed();
    create_empty_file(path);
    open(path);
}

void FileTree::open(const std::filesystem::path& path) {
    require_closed();
    std::fstream::open(path, std::ios::in | std::ios::out | std::ios::binary);
    if (!*this) {
        throw std::ios_base::failure("Cannot open tree file");
    }
    try {
        seekg(0, std::ios::end);
        const auto length = static_cast<std::streamoff>(tellg());
        check_io();
        if (length < static_cast<std::streamoff>(root_size)) {
            throw std::runtime_error("Missing root field");
        }
        file_size_ = static_cast<Offset>(length);
        seekg(0);
        root_ = read_le<Offset>(*this);
        validate();
    } catch (...) {
        std::fstream::close();
        clear();
        reset_metadata();
        throw;
    }
}

void FileTree::close() {
    clear();
    if (is_open()) {
        std::fstream::close();
    }
    reset_metadata();
    check_io();
}

void FileTree::require_closed() const {
    if (is_open()) {
        throw std::logic_error("Close the current tree file first");
    }
}

void FileTree::require_ready() const {
    if (!is_open()) {
        throw std::logic_error("Create or open a tree file first");
    }
    check_io();
}

void FileTree::check_io() const {
    if (!*this) {
        throw std::ios_base::failure("Tree file I/O failed");
    }
}

void FileTree::flush_checked() {
    flush();
    check_io();
}

void FileTree::reset_metadata() {
    root_ = 0;
    file_size_ = 0;
    value_count_ = 0;
    node_count_ = 0;
}

FileTree::Header FileTree::read_header(Offset offset) {
    if (offset < root_size || offset > file_size_ ||
        file_size_ - offset < header_size) {
        throw std::runtime_error("Incomplete node header");
    }
    seekg(static_cast<std::streamoff>(offset));
    const Header header{
        read_le<Offset>(*this),
        read_le<Offset>(*this),
        read_le<std::uint32_t>(*this),
        read_le<std::uint32_t>(*this),
    };
    if (header.count == 0 || header.count > header.capacity ||
        record_size(header.capacity) > file_size_ - offset ||
        header.count > std::vector<Value>{}.max_size()) {
        throw std::runtime_error("Invalid node count or capacity");
    }
    return header;
}

FileTree::Node FileTree::read_node(Offset offset) {
    const auto header = read_header(offset);
    Node node{offset, header.left, header.right, header.capacity, {}};
    node.values.resize(header.count);
    for (auto& value : node.values) {
        value = read_value(*this);
    }
    return node;
}

void FileTree::validate() {
    // Index record boundaries so that a link into an array is not mistaken for
    // a node.
    std::unordered_set<Offset> unvisited;
    for (Offset offset = root_size; offset < file_size_;) {
        const auto header = read_header(offset);
        unvisited.insert(offset);
        offset += record_size(header.capacity);
    }

    struct Bounds {
        Offset offset;
        Value lower;
        Value upper;
    };
    std::vector<Bounds> pending;
    if (root_ != 0) {
        pending.push_back({root_, std::numeric_limits<Value>::min(),
                           std::numeric_limits<Value>::max()});
    }
    while (!pending.empty()) {
        const auto [offset, lower, upper] = pending.back();
        pending.pop_back();
        if (unvisited.erase(offset) == 0) {
            throw std::runtime_error("Invalid or repeated node link");
        }
        const auto node = read_node(offset);
        const Value key = bucket(node.values.front());
        if (key <= lower || key >= upper || bucket(node.values.back()) != key) {
            throw std::runtime_error("Invalid tree order");
        }
        for (std::size_t i = 1; i < node.values.size(); ++i) {
            if (node.values[i] < node.values[i - 1]) {
                throw std::runtime_error("Invalid tree order");
            }
        }
        value_count_ += node.values.size();
        ++node_count_;
        if (node.right != 0) {
            pending.push_back({node.right, key, upper});
        }
        if (node.left != 0) {
            pending.push_back({node.left, lower, key});
        }
    }
}

void FileTree::write_node(const Node& node, Offset offset) {
    seekp(static_cast<std::streamoff>(offset));
    write_le(*this, node.left);
    write_le(*this, node.right);
    write_le(*this, static_cast<std::uint32_t>(node.values.size()));
    write_le(*this, node.capacity);
    for (const Value value : node.values) {
        write_le(*this, static_cast<std::uint32_t>(value));
    }
    for (std::size_t i = node.values.size(); i < node.capacity; ++i) {
        write_le(*this, std::uint32_t{0});
    }
}

FileTree::Offset FileTree::append_node(const Node& node) {
    const Offset offset = file_size_;
    const Offset size = record_size(node.capacity);
    if (size > max_file_size - offset) {
        throw std::length_error("Tree file offset limit exceeded");
    }
    write_node(node, offset);
    flush_checked();
    file_size_ += size;
    return offset;
}

void FileTree::write_link(Offset field, Offset target) {
    seekp(static_cast<std::streamoff>(field));
    write_le(*this, target);
}

void FileTree::replace_link(Offset field, Offset target) {
    write_link(field, target);
    flush_checked();
    if (field == 0) {
        root_ = target;
    }
}

FileTree::Location FileTree::locate(Value value) {
    const auto key = bucket(value);
    Location location{0, root_};
    while (location.node != 0) {
        const auto header = read_header(location.node);
        const auto first = read_value(*this);
        const auto current = bucket(first);
        if (key == current) {
            break;
        }
        if (key < current) {
            location = {location.node, header.left};
        } else {
            location = {location.node + right_field, header.right};
        }
    }
    return location;
}

void FileTree::insert(Value value) {
    require_ready();
    const auto location = locate(value);
    if (location.node == 0) {
        const auto offset = append_node({0, 0, 0, initial_capacity, {value}});
        replace_link(location.incoming, offset);
        ++node_count_;
    } else {
        auto node = read_node(location.node);
        const bool grow = node.values.size() == node.capacity;
        if (grow) {
            if (node.capacity > std::numeric_limits<std::uint32_t>::max() / 2) {
                throw std::length_error("Tree node capacity limit exceeded");
            }
            node.capacity *= 2;
        }
        const auto index =
            boundary_index(node.values, value, Boundary::greater);
        node.values.insert(node.values.begin() + index, value);
        if (grow) {
            const auto offset = append_node(node);
            replace_link(location.incoming, offset);
        } else {
            write_node(node, location.node);
            flush_checked();
        }
    }
    ++value_count_;
}

std::uint32_t FileTree::count(Value value) {
    require_ready();
    const auto location = locate(value);
    if (location.node == 0) {
        return 0;
    }
    const auto node = read_node(location.node);
    const auto first = boundary_index(node.values, value, Boundary::at_least);
    const auto last = boundary_index(node.values, value, Boundary::greater);
    return static_cast<std::uint32_t>(last - first);
}

void FileTree::unlink_node(Location location, const Node& node) {
    Offset replacement = node.left != 0 ? node.left : node.right;
    if (node.left != 0 && node.right != 0) {
        Offset successor = node.right;
        Offset incoming = node.offset + right_field;
        auto header = read_header(successor);
        while (header.left != 0) {
            incoming = successor;
            successor = header.left;
            header = read_header(successor);
        }
        if (successor != node.right) {
            // Detach the successor before linking it to the old right subtree.
            write_link(incoming, header.right);
            write_link(successor + right_field, node.right);
        }
        write_link(successor, node.left);
        replacement = successor;
    }
    replace_link(location.incoming, replacement);
}

bool FileTree::erase(Value value) {
    require_ready();
    const auto location = locate(value);
    if (location.node == 0) {
        return false;
    }
    auto node = read_node(location.node);
    const auto index = boundary_index(node.values, value, Boundary::at_least);
    if (index == node.values.size() || node.values[index] != value) {
        return false;
    }
    if (node.values.size() == 1) {
        unlink_node(location, node);
        --node_count_;
    } else {
        node.values.erase(node.values.begin() + index);
        write_node(node, location.node);
        flush_checked();
    }
    --value_count_;
    return true;
}

std::vector<FileTree::Node> FileTree::inspect() {
    require_ready();
    std::vector<Node> nodes;
    std::vector<Offset> pending;
    if (root_ != 0) {
        pending.push_back(root_);
    }
    while (!pending.empty()) {
        auto node = read_node(pending.back());
        pending.pop_back();
        if (node.right != 0) {
            pending.push_back(node.right);
        }
        if (node.left != 0) {
            pending.push_back(node.left);
        }
        nodes.push_back(std::move(node));
    }
    return nodes;
}

std::vector<FileTree::Value> FileTree::in_order() {
    require_ready();
    std::vector<Value> values;
    std::vector<Node> pending;
    Offset offset = root_;
    while (offset != 0 || !pending.empty()) {
        while (offset != 0) {
            pending.push_back(read_node(offset));
            offset = pending.back().left;
        }
        const auto& node = pending.back();
        values.insert(values.end(), node.values.begin(), node.values.end());
        offset = node.right;
        pending.pop_back();
    }
    return values;
}

std::uint64_t FileTree::value_count() const {
    require_ready();
    return value_count_;
}

std::uint64_t FileTree::node_count() const {
    require_ready();
    return node_count_;
}
