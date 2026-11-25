#include "aptdat/AptDatParser.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("apt.dat version header", "[parser]")
{
    CHECK(aptdat::parseVersionHeader("1200 Version - data cycle 2401") == 1200);
    CHECK(aptdat::parseVersionHeader("1100 Version - X-Plane 11") == 1100);
    CHECK(aptdat::parseVersionHeader("1    1234 0 0 EDDM Muenchen") == 0);
    CHECK(aptdat::parseVersionHeader("") == 0);
}

// Put small apt.dat snippets for parser tests into tests/data/
// (APTNAV_TEST_DATA_DIR points there).
