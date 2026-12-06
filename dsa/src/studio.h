#pragma once

#include <cstdint>
#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/http.h"

// Folders used when the build gives none, the CMake file points them at the dsa folder
#ifndef BB_UI_DIR
#define BB_UI_DIR "ui"
#endif
#ifndef BB_DATA_DIR
#define BB_DATA_DIR "data"
#endif

// Name of this engine in every answer
const char* const ENGINE = "cpp";

// Port the studio uses when none is given
const int STUDIO_PORT = 8765;

// Where the studio finds its files
struct StudioPaths {
    // The page files, and the saved library builds in its cache folder
    std::string ui = BB_UI_DIR;
    // The chip file and the circuits folder
    std::string data = BB_DATA_DIR;
};

// The solve options a page sends in the query string
struct StudioOptions {
    std::string gates = "best";
    std::string improve = "tabu";
    std::string mode = "price";
    bool morph = true;
    bool strip_aware = true;
    double time = 20;
    int seed = 0;
};

// Gate methods, improvement methods and cost modes the page may ask for
Vec<std::string> gate_methods();
Vec<std::string> improve_methods();
Vec<std::string> cost_modes();

// The ten test circuits in the order of the proposal
Vec<std::string> library_names();

// Read the solve options with the command line defaults, throws on a bad value
// Time defaults to 20 seconds, and improve to tabu for best and none for every other method
StudioOptions read_options(const HashMap<std::string, std::string>& query);

// A truth table as lowercase hex text with no prefix, the same as Python format with x
// The page gets text because a browser number cannot hold all 64 bits exactly
std::string mask_hex(uint64_t mask);

// Split a request body at a line that holds only the catalog mark
// The circuit file comes before it and a chip file after it, returns false when there is no such line
bool split_body(const std::string& body, std::string& circuit, std::string& catalog);

// Answer one request, the API routes return JSON and any other GET is a file of the page
HttpResponse studio_handle(const StudioPaths& paths, const std::string& method, const std::string& target,
                           const std::string& body);

// Solve every library circuit with the default options and save the results for the page
void precompute(const StudioPaths& paths, double seconds);
