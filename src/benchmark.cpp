#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <exception>
#include <iomanip>
#include <iostream>
#include <random>
#include <ratio>
#include <vector>

#include "file_tree.hpp"
#include "temp_directory.hpp"

constexpr int repeat_count = 5;

static double median(std::array<double, repeat_count> times) {
    for (std::size_t i = 1; i < times.size(); ++i) {
        const double current = times[i];
        std::size_t position = i;
        while (position > 0 && times[position - 1] > current) {
            times[position] = times[position - 1];
            --position;
        }
        times[position] = current;
    }
    return times[times.size() / 2];
}

int main() {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    constexpr std::array sizes{1000, 5000, 10000};
    constexpr unsigned seed = 7505;
    std::mt19937 generator(seed);
    std::vector<FileTree::Value> numbers(sizes.back());
    for (auto& number : numbers) {
        number = static_cast<FileTree::Value>(generator() % 200001) - 100000;
    }

    std::cout << "Seed: " << seed << "; repetitions: " << repeat_count << '\n'
              << "size run insert_ms traverse_ms total_ms\n"
              << std::fixed << std::setprecision(3);
    try {
        for (const int size : sizes) {
            auto expected =
                std::vector(numbers.begin(), numbers.begin() + size);
            std::sort(expected.begin(), expected.end());
            std::array<double, repeat_count> insert_times{};
            std::array<double, repeat_count> traverse_times{};
            std::array<double, repeat_count> total_times{};

            for (int run = 0; run < repeat_count; ++run) {
                const TempDirectory directory;
                FileTree tree;
                tree.create(directory.get() / "benchmark.bin");

                const auto start = Clock::now();
                for (int i = 0; i < size; ++i) {
                    tree.insert(numbers[i]);
                }
                const auto inserted = Clock::now();
                const auto sorted = tree.in_order();
                const auto finished = Clock::now();

                tree.close();
                if (sorted != expected) {
                    std::cerr << "Mismatch with std::sort: size " << size
                              << ", run " << run + 1 << '\n';
                    return 1;
                }

                insert_times[run] = Milliseconds(inserted - start).count();
                traverse_times[run] = Milliseconds(finished - inserted).count();
                total_times[run] = Milliseconds(finished - start).count();
                std::cout << size << ' ' << run + 1 << ' ' << insert_times[run]
                          << ' ' << traverse_times[run] << ' '
                          << total_times[run] << '\n';
            }
            std::cout << size << " median " << median(insert_times) << ' '
                      << median(traverse_times) << ' ' << median(total_times)
                      << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << "Benchmark failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "All results matched std::sort.\n";
}
