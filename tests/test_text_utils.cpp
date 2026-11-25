// Tests for the internal helpers in libaptdat/src (LineReader.h, Fields.h).

#include "Fields.h"
#include "LineReader.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <utility>
#include <vector>

using aptnav::test::TempRoot;
using namespace aptdat::detail;

namespace {

using Lines = std::vector<std::pair<std::string, std::uint64_t>>;

// Reference implementation: split on '\n', strip one trailing '\r'.
Lines naiveSplit(const std::string &s)
{
    Lines out;
    std::size_t start = 0;
    while (start < s.size()) {
        std::size_t nl = s.find('\n', start);
        std::size_t end = nl == std::string::npos ? s.size() : nl;
        std::string line = s.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        out.emplace_back(line, start);
        if (nl == std::string::npos) {
            break;
        }
        start = nl + 1;
    }
    return out;
}

} // namespace

TEST_CASE("forEachLine matches a naive split for any chunk size", "[text]")
{
    const std::string content = "A\r\n1200 Version\n\n" + std::string(300, 'x') + "\n" +
                                "1 10 0 0 XAAA name\r\n\r\n99";
    TempRoot root;
    const auto file = root.write("f.txt", content);

    const auto chunk = GENERATE(std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{7},
                                std::size_t{64}, kDefaultChunkSize);
    Lines got;
    REQUIRE(forEachLine(file, [&](std::string_view line, std::uint64_t off) {
        got.emplace_back(std::string(line), off);
        return true;
    }, {.chunkSize = chunk}));
    CHECK(got == naiveSplit(content));
}

TEST_CASE("forEachLine starts at an offset", "[text]")
{
    const std::string content = "first\nsecond\r\nthird";
    TempRoot root;
    const auto file = root.write("f.txt", content);

    const auto chunk = GENERATE(std::size_t{1}, std::size_t{4}, kDefaultChunkSize);
    Lines got;
    REQUIRE(forEachLine(file, [&](std::string_view line, std::uint64_t off) {
        got.emplace_back(std::string(line), off);
        return true;
    }, {.startOffset = 6, .chunkSize = chunk}));
    CHECK(got == Lines{{"second", 6}, {"third", 14}});

    int calls = 0;
    CHECK(forEachLine(file, [&](std::string_view, std::uint64_t) { return ++calls, true; },
                      {.startOffset = content.size()}));
    CHECK(calls == 0);
    CHECK_FALSE(forEachLine(file, [](std::string_view, std::uint64_t) { return true; },
                            {.startOffset = content.size() + 1}));
}

TEST_CASE("forEachLine stops early and reports missing files", "[text]")
{
    TempRoot root;
    const auto file = root.write("f.txt", "a\nb\nc\n");

    int n = 0;
    REQUIRE(forEachLine(file, [&](std::string_view, std::uint64_t) { return ++n < 2; }));
    CHECK(n == 2);

    CHECK_FALSE(forEachLine(root.path / "missing.txt", [](std::string_view, std::uint64_t) { return true; }));
}

TEST_CASE("Fields: next, skip, rest", "[text]")
{
    Fields f("1    1500 0 0 XAAA  Alpha  Field \r");
    CHECK(f.next() == "1");
    CHECK(f.next() == "1500");
    CHECK(f.skip(2));
    CHECK(f.next() == "XAAA");
    CHECK(f.rest() == "Alpha  Field");

    Fields g("102 H1");
    CHECK_FALSE(g.skip(3));
    CHECK(g.next().empty());
}

TEST_CASE("toDouble / toInt", "[text]")
{
    using Catch::Approx;
    CHECK(*toDouble("47.5") == Approx(47.5));
    CHECK(*toDouble("-142.5229183") == Approx(-142.5229183));
    CHECK(*toDouble("0") == Approx(0.0));
    CHECK(*toDouble("1e3") == Approx(1000.0));
    CHECK_FALSE(toDouble(""));
    CHECK_FALSE(toDouble("abc"));
    CHECK_FALSE(toDouble("1.5x"));

    CHECK(*toInt("1302") == 1302);
    CHECK(*toInt("-7") == -7);
    CHECK_FALSE(toInt("12a"));
    CHECK_FALSE(toInt(""));
}
