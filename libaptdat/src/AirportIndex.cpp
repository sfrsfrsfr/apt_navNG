#include "aptdat/AirportIndex.h"

#include "Fields.h"
#include "LineReader.h"

#include <optional>
#include <system_error>

namespace fs = std::filesystem;

namespace aptdat {

namespace {

using detail::Fields;
using detail::toDouble;

std::string upper(std::string_view s)
{
    std::string out(s);
    for (char &c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

// Position candidates collected while scanning one airport's rows.
struct PositionState {
    std::optional<double> datumLat;
    std::optional<double> datumLon;
    std::optional<LatLon> firstRunwayCentre;

    void reset() { *this = {}; }

    void setRunwayCentre(std::string_view lat1, std::string_view lon1, std::string_view lat2,
                         std::string_view lon2)
    {
        if (firstRunwayCentre) {
            return;
        }
        auto a = toDouble(lat1), b = toDouble(lon1), c = toDouble(lat2), d = toDouble(lon2);
        if (a && b && c && d) {
            firstRunwayCentre = LatLon{(*a + *c) / 2.0, (*b + *d) / 2.0};
        }
    }

    void apply(IndexedAirport &apt) const
    {
        if (datumLat && datumLon) {
            apt.position = {*datumLat, *datumLon};
            apt.hasPosition = true;
        } else if (firstRunwayCentre) {
            apt.position = *firstRunwayCentre;
            apt.hasPosition = true;
        }
    }
};

} // namespace

bool AirportIndex::build(const std::vector<SceneryPack> &packs, std::stop_token stop)
{
    files_.clear();
    airports_.clear();
    byIdent_.clear();
    overridden_ = 0;
    airports_.reserve(48000);
    byIdent_.reserve(48000);

    for (const auto &pack : packs) {
        if (!pack.enabled) {
            continue;
        }
        fs::path aptDat = pack.path / "Earth nav data" / "apt.dat";
        std::error_code ec;
        if (!fs::is_regular_file(aptDat, ec)) {
            continue;
        }

        const auto fileIndex = static_cast<std::uint32_t>(files_.size());
        files_.push_back(std::move(aptDat));
        scanFile(files_.back(), fileIndex, stop);

        if (stop.stop_requested()) {
            files_.clear();
            airports_.clear();
            byIdent_.clear();
            overridden_ = 0;
            return false;
        }
    }
    return true;
}

void AirportIndex::scanFile(const fs::path &aptDat, std::uint32_t fileIndex, const std::stop_token &stop)
{
    IndexedAirport *cur = nullptr; // airport whose rows are being read, null if none/skipped
    PositionState pos;

    auto finish = [&] {
        if (cur) {
            pos.apply(*cur);
            cur = nullptr;
        }
        pos.reset();
    };

    detail::forEachLine(aptDat, [&](std::string_view line, std::uint64_t offset) {
        // Cheap pre-filter: every row we care about starts with '1' or '9'.
        if (line.empty() || (line.front() != '1' && line.front() != '9')) {
            return true;
        }

        Fields f(line);
        const std::string_view code = f.next();

        if (code == "1" || code == "16" || code == "17") {
            finish();
            if (stop.stop_requested()) {
                return false;
            }

            const auto elevation = toDouble(f.next());
            f.skip(2); // deprecated fields
            const std::string_view ident = f.next();
            if (ident.empty()) {
                return true;
            }

            std::string key = upper(ident);
            if (byIdent_.contains(key)) {
                ++overridden_; // higher-priority pack (or earlier in this file) wins
                return true;
            }

            IndexedAirport &apt = airports_.emplace_back();
            apt.ident = std::string(ident);
            apt.name = std::string(f.rest());
            apt.rowCode = code == "1" ? 1 : (code == "16" ? 16 : 17);
            apt.elevationFt = elevation.value_or(0.0);
            apt.fileIndex = fileIndex;
            apt.offset = offset;
            byIdent_.emplace(std::move(key), static_cast<std::uint32_t>(airports_.size() - 1));
            cur = &apt;
            return true;
        }

        if (!cur) {
            return true;
        }

        if (code == "1302") {
            const std::string_view key = f.next();
            const std::string_view value = f.rest();
            if (key == "icao_code") {
                cur->icaoCode = std::string(value);
            } else if (key == "datum_lat") {
                pos.datumLat = toDouble(value);
            } else if (key == "datum_lon") {
                pos.datumLon = toDouble(value);
            }
        } else if (code == "100") {
            // 100 width surf shoulder smooth centre edge signs | name lat lon ... (x2)
            if (f.skip(8)) {
                auto lat1 = f.next(), lon1 = f.next();
                if (f.skip(7)) {
                    auto lat2 = f.next(), lon2 = f.next();
                    pos.setRunwayCentre(lat1, lon1, lat2, lon2);
                }
            }
        } else if (code == "101") {
            // 101 width buoys | name lat lon | name lat lon
            if (f.skip(3)) {
                auto lat1 = f.next(), lon1 = f.next();
                if (f.skip(1)) {
                    auto lat2 = f.next(), lon2 = f.next();
                    pos.setRunwayCentre(lat1, lon1, lat2, lon2);
                }
            }
        } else if (code == "102") {
            // 102 name lat lon heading length width ...
            if (f.skip(1)) {
                auto lat = f.next(), lon = f.next();
                pos.setRunwayCentre(lat, lon, lat, lon);
            }
        } else if (code == "99") {
            finish();
        }
        return true;
    });

    finish(); // file without trailing 99
}

const IndexedAirport *AirportIndex::find(std::string_view ident) const
{
    auto it = byIdent_.find(upper(ident));
    return it == byIdent_.end() ? nullptr : &airports_[it->second];
}

std::optional<AirportLocation> AirportIndex::locate(std::string_view ident) const
{
    const IndexedAirport *apt = find(ident);
    if (!apt) {
        return std::nullopt;
    }
    return AirportLocation{files_[apt->fileIndex], apt->offset};
}

} // namespace aptdat
