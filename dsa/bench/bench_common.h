#pragma once

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "ds/sort.h"
#include "ds/vec.h"
#include "src/clock.h"
#include "src/text.h"

// Where benchmark results are written, relative to the dsa folder
inline std::string results_dir() {
    std::filesystem::create_directories("results");
    return "results/";
}

// The compiler the benchmark was built with
inline std::string compiler_name() {
#if defined(_MSC_VER)
    return "MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    return "clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
    return "g++ " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#else
    return "unknown compiler";
#endif
}

// Median of some timings
inline double median(Vec<double> values) {
    sort_vec(values);
    return values[values.size() / 2];
}

// Write lines to a file and say where they went
inline void write_lines(const std::string& path, const Vec<std::string>& lines) {
    std::ofstream out(path, std::ios::binary);
    for (const std::string& line : lines) {
        out << line << "\n";
    }
    std::cout << "wrote " << path << "\n";
}
