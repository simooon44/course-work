#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <istream>
#include <sstream>
#include <string>
#include <vector>

#include "file_tree.hpp"
#include "template_demo.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

static bool read_number(const char* prompt, std::int32_t& value) {
    std::cout << prompt;
    std::string line;
    if (!std::getline(std::cin, line)) {
        return false;
    }
    std::istringstream input(line);
    if (!(input >> value) || !(input >> std::ws).eof()) {
        std::cout << "Введите целое число от -2147483648 до 2147483647.\n";
        return false;
    }
    return true;
}

static void print_values(const std::vector<FileTree::Value>& values) {
    if (values.empty()) {
        std::cout << "Дерево пусто.\n";
        return;
    }
    const char* separator = "";
    for (const auto value : values) {
        std::cout << separator << value;
        separator = " ";
    }
    std::cout << '\n';
}

static void print_tree(FileTree& tree) {
    const auto nodes = tree.inspect();
    if (nodes.empty()) {
        std::cout << "Дерево пусто.\n";
        return;
    }
    std::cout << "Корень: " << nodes.front().offset << '\n';
    for (const auto& node : nodes) {
        std::cout << "Вершина " << node.offset << " (лево " << node.left
                  << ", право " << node.right << ", заполнено "
                  << node.values.size() << '/' << node.capacity << "): ";
        print_values(node.values);
    }
}

static void print_count(const FileTree& tree) {
    std::cout << "Значений: " << tree.value_count() << '\n';
}

int main() {
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    FileTree tree;
    while (std::cin) {
        std::cout
            << "\n1. Создать файл      2. Открыть файл      3. Закрыть файл\n"
               "4. Добавить число    5. Найти число       6. Удалить число\n"
               "7. Показать дерево   8. Вывести по порядку\n"
               "9. Состояние         10. Проверить шаблон  0. Выход\n";
        std::int32_t command;
        if (!read_number("Команда: ", command)) {
            continue;
        }
        if (command >= 3 && command <= 9 && !tree.is_open()) {
            std::cout << "Сначала создайте или откройте файл.\n";
            continue;
        }

        try {
            std::int32_t value;
            switch (command) {
                case 0:
                    tree.close();
                    return 0;
                case 1:
                case 2: {
                    if (tree.is_open()) {
                        std::cout << "Сначала закройте текущий файл.\n";
                        break;
                    }
                    std::cout << "Путь к файлу: ";
                    std::string line;
                    if (!std::getline(std::cin, line)) {
                        break;
                    }
                    if (line.find_first_not_of(" \t\r") == std::string::npos) {
                        std::cout << "Путь не может быть пустым.\n";
                        break;
                    }
                    const auto path = std::filesystem::u8path(line);
                    if (command == 1) {
                        tree.create(path);
                        std::cout << "Файл создан.\n";
                    } else {
                        tree.open(path);
                        std::cout << "Файл открыт.\n";
                    }
                    print_count(tree);
                    break;
                }
                case 3:
                    tree.close();
                    std::cout << "Файл закрыт.\n";
                    break;
                case 4:
                    if (read_number("Число: ", value)) {
                        tree.insert(value);
                        print_count(tree);
                    }
                    break;
                case 5:
                    if (read_number("Число: ", value)) {
                        std::cout << "Вхождений: " << tree.count(value) << '\n';
                    }
                    break;
                case 6:
                    if (read_number("Число: ", value)) {
                        if (tree.erase(value)) {
                            std::cout << "Удалено одно вхождение.\n";
                            print_count(tree);
                        } else {
                            std::cout << "Число не найдено.\n";
                        }
                    }
                    break;
                case 7:
                    print_tree(tree);
                    break;
                case 8:
                    print_values(tree.in_order());
                    break;
                case 9:
                    print_count(tree);
                    std::cout << "Вершин: " << tree.node_count() << '\n';
                    break;
                case 10:
                    run_template_demo(std::cout);
                    break;
                default:
                    std::cout << "Нет такой команды.\n";
                    break;
            }
        } catch (const std::exception& error) {
            std::cout << "Ошибка: " << error.what() << '\n';
        }
    }
}
