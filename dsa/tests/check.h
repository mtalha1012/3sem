#pragma once

#include <cstring>
#include <iostream>
#include <string>

// One registered test with its name and function
struct TestCase {
    const char* name;
    void (*run)();
};

// Fixed table of every test in this program
inline TestCase test_table[256];
inline int test_count = 0;
inline int check_failures = 0;
inline int check_total = 0;

// Add a test to the table, called before main runs
inline bool add_test_case(const char* name, void (*run)()) {
    test_table[test_count].name = name;
    test_table[test_count].run = run;
    test_count++;
    return true;
}

// Record one check and print it when it fails
inline void check_true(bool ok, const char* text, const char* file, int line) {
    check_total++;
    if (!ok) {
        check_failures++;
        std::cout << "  FAILED " << file << ":" << line << "  " << text << "\n";
    }
}

// Check that two values are equal and print both when they are not
template <typename A, typename B>
void check_equal(const A& a, const B& b, const char* text, const char* file, int line) {
    check_total++;
    if (!(a == b)) {
        check_failures++;
        std::cout << "  FAILED " << file << ":" << line << "  " << text << "  got " << a << " and " << b << "\n";
    }
}

// Check that running body throws an error whose message contains the given text
template <typename Body>
void check_throws(Body body, const char* expect, const char* text, const char* file, int line) {
    check_total++;
    try {
        body();
    } catch (const std::exception& err) {
        if (std::strstr(err.what(), expect) == nullptr) {
            check_failures++;
            std::cout << "  FAILED " << file << ":" << line << "  " << text << "  message was " << err.what() << "\n";
        }
        return;
    }
    check_failures++;
    std::cout << "  FAILED " << file << ":" << line << "  " << text << "  did not throw\n";
}

#define TEST(name)                                                             \
    static void test_##name();                                                  \
    [[maybe_unused]] static bool registered_##name = add_test_case(#name, test_##name); \
    static void test_##name()

#define CHECK(...) check_true((__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define CHECK_EQ(a, b) check_equal((a), (b), #a " == " #b, __FILE__, __LINE__)
#define CHECK_THROWS(expr, expect) check_throws([&]() { expr; }, expect, #expr, __FILE__, __LINE__)

// Run every test, or only those whose name contains the first argument
int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : "";
    int ran = 0;
    int failed_tests = 0;
    for (int i = 0; i < test_count; i++) {
        if (std::strstr(test_table[i].name, filter) == nullptr) {
            continue;
        }
        int before = check_failures;
        std::cout << test_table[i].name << "\n";
        test_table[i].run();
        ran++;
        if (check_failures > before) {
            failed_tests++;
        }
    }
    std::cout << ran - failed_tests << " of " << ran << " tests passed, " << check_total << " checks\n";
    return failed_tests == 0 ? 0 : 1;
}
