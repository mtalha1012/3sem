#pragma once

#include <string>

#include "ds/vec.h"
#include "src/model.h"
#include "src/place.h"
#include "src/wire.h"

// Result of checking a physical build
struct VerifyResult {
    bool ok = false;
    Vec<std::string> problems;
};

// Number of a strip for union find, the two rails first then every column half
int strip_number(const Strip& s);

// Check the physical build and list every problem in plain words
// It only looks at chips, wires, switches and LEDs, never at the logic circuit
VerifyResult verify(const Spec& spec, const Placement& p, const Wiring& w, const Catalog& cat);
