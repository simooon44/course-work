#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

class FileTree : public std::fstream {
   public:
    using Value = std::int32_t;
    using Offset = std::uint64_t;

    struct Node {
        Offset offset;
        Offset left;
        Offset right;
        std::uint32_t capacity;
        std::vector<Value> values;
    };

    FileTree() = default;
    FileTree(FileTree&&) = delete;
    FileTree& operator=(FileTree&&) = delete;

    void create(const std::filesystem::path& path);
    void open(const std::filesystem::path& path);
    void close();

    void insert(Value value);
    std::uint32_t count(Value value);
    bool erase(Value value);
    std::vector<Node> inspect();
    std::vector<Value> in_order();
    std::uint64_t value_count() const;
    std::uint64_t node_count() const;

   private:
    struct Header {
        Offset left;
        Offset right;
        std::uint32_t count;
        std::uint32_t capacity;
    };

    struct Location {
        Offset incoming;
        Offset node;
    };

    void require_closed() const;
    void require_ready() const;
    void check_io() const;
    void flush_checked();
    void reset_metadata();
    void validate();

    Header read_header(Offset offset);
    Node read_node(Offset offset);
    Offset append_node(const Node& node);
    void write_node(const Node& node, Offset offset);
    void write_link(Offset field, Offset target);
    void replace_link(Offset field, Offset target);
    Location locate(Value value);
    void unlink_node(Location location, const Node& node);

    Offset root_ = 0;
    Offset file_size_ = 0;
    std::uint64_t value_count_ = 0;
    std::uint64_t node_count_ = 0;
};
