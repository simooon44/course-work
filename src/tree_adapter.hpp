#pragma once

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "file_tree.hpp"

struct Money {
    std::int32_t rubles;
    std::int32_t kopecks;

    bool operator==(const Money& other) const {
        return rubles == other.rubles && kopecks == other.kopecks;
    }
};

struct IntegerCodec {
    static FileTree::Value encode(FileTree::Value value) { return value; }
    static FileTree::Value decode(FileTree::Value value) { return value; }
};

struct MoneyCodec {
    static FileTree::Value encode(Money money) {
        const auto cents = std::int64_t{money.rubles} * 100 + money.kopecks;
        if (money.rubles < 0 || money.kopecks < 0 || money.kopecks >= 100 ||
            cents > std::numeric_limits<FileTree::Value>::max()) {
            throw std::invalid_argument("Некорректная сумма");
        }
        return static_cast<FileTree::Value>(cents);
    }

    static Money decode(FileTree::Value cents) {
        if (cents < 0) {
            throw std::invalid_argument(
                "Код суммы не может быть отрицательным");
        }
        return {cents / 100, cents % 100};
    }
};

template <typename T, typename Codec>
class TreeAdapter {
   public:
    explicit TreeAdapter(FileTree& tree) : tree(tree) {}

    void insert(T value) { tree.insert(Codec::encode(value)); }
    std::uint32_t count(T value) { return tree.count(Codec::encode(value)); }
    bool erase(T value) { return tree.erase(Codec::encode(value)); }

    std::vector<T> in_order() {
        std::vector<T> result;
        for (auto value : tree.in_order()) {
            result.push_back(Codec::decode(value));
        }
        return result;
    }

   private:
    FileTree& tree;
};
