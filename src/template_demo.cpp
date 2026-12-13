#include "template_demo.hpp"

#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <ostream>
#include <stdexcept>
#include <vector>

#include "file_tree.hpp"
#include "temp_directory.hpp"
#include "tree_adapter.hpp"

class TemplateScenario {
   public:
    virtual ~TemplateScenario() = default;
    virtual void run(const std::filesystem::path& directory,
                     std::ostream& output) const = 0;
};

class IntegerScenario final : public TemplateScenario {
   public:
    void run(const std::filesystem::path& directory,
             std::ostream& output) const override {
        const auto path = directory / "integers.bin";
        FileTree tree;
        TreeAdapter<std::int32_t, IntegerCodec> adapter(tree);
        tree.create(path);
        adapter.insert(5);
        adapter.insert(-1);
        adapter.insert(5);
        const auto count = adapter.count(5);
        const bool erased = adapter.erase(5);
        tree.close();
        tree.open(path);
        const auto values = adapter.in_order();
        if (count != 2 || !erased ||
            values != std::vector<std::int32_t>{-1, 5}) {
            throw std::runtime_error("Проверка int32_t не пройдена");
        }
        output << "int32_t: вставили 5, -1, 5; найдено пятёрок: " << count
               << "; удалили одну; после открытия: " << values[0] << ' '
               << values[1] << '\n';
    }
};

class MoneyScenario final : public TemplateScenario {
   public:
    void run(const std::filesystem::path& directory,
             std::ostream& output) const override {
        const auto path = directory / "money.bin";
        const Money amount{123, 5};
        FileTree tree;
        TreeAdapter<Money, MoneyCodec> adapter(tree);
        tree.create(path);
        adapter.insert(amount);
        adapter.insert(amount);
        const auto count = adapter.count(amount);
        const bool erased = adapter.erase(amount);
        bool rejected = false;
        try {
            adapter.insert({123, 100});
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        tree.close();
        tree.open(path);
        const auto codes = tree.in_order();
        const auto amounts = adapter.in_order();
        if (count != 2 || !erased || !rejected ||
            codes != std::vector<std::int32_t>{12305} ||
            amounts != std::vector<Money>{amount}) {
            throw std::runtime_error("Проверка Money не пройдена");
        }
        output << "Money: вставили 123 руб. 5 коп. дважды; найдено: " << count
               << "; удалили одно вхождение; 100 копеек отклонены.\n"
               << "После открытия: код " << codes[0] << ", сумма "
               << amounts[0].rubles << ',' << std::setw(2) << std::setfill('0')
               << amounts[0].kopecks << std::setfill(' ') << '\n';
    }
};

void run_template_demo(std::ostream& output) {
    const TempDirectory directory;
    const IntegerScenario integers;
    const MoneyScenario money;
    const TemplateScenario* scenarios[]{&integers, &money};
    for (const auto* scenario : scenarios) {
        scenario->run(directory.get(), output);
    }
}
