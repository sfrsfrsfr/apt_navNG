#include "aptdat/AptDatParser.h"

#include "Fields.h"
#include "LineReader.h"

#include <charconv>
#include <string>

namespace aptdat {

int parseVersionHeader(std::string_view line)
{
    int version = 0;
    auto [ptr, ec] = std::from_chars(line.data(), line.data() + line.size(), version);
    if (ec != std::errc{} || std::string_view(ptr, line.data() + line.size()).substr(0, 8) != " Version") {
        return 0;
    }
    return version;
}

namespace {

using detail::Fields;
using detail::toDouble;
using detail::toInt;

// Field reader that records whether all required fields were present and valid.
class Row {
public:
    explicit Row(Fields &f) : f_(f) {}

    double num()
    {
        auto v = toDouble(f_.next());
        ok_ = ok_ && v.has_value();
        return v.value_or(0.0);
    }
    int integer()
    {
        auto v = toInt(f_.next());
        ok_ = ok_ && v.has_value();
        return v.value_or(0);
    }
    std::string_view word()
    {
        auto w = f_.next();
        ok_ = ok_ && !w.empty();
        return w;
    }
    LatLon latLon()
    {
        LatLon p;
        p.lat = num();
        p.lon = num();
        return p;
    }
    // Optional trailing fields
    int optInteger(int fallback)
    {
        return toInt(f_.next()).value_or(fallback);
    }
    double optNum(double fallback)
    {
        return toDouble(f_.next()).value_or(fallback);
    }
    std::string rest() const { return std::string(f_.rest()); }
    bool ok() const { return ok_; }

private:
    Fields &f_;
    bool ok_ = true;
};

std::vector<std::string> splitWords(std::string_view s, char sep = 0)
{
    std::vector<std::string> out;
    if (sep == 0) {
        Fields f(s);
        for (auto w = f.next(); !w.empty(); w = f.next()) {
            out.emplace_back(w);
        }
        return out;
    }
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = std::min(s.find(sep, start), s.size());
        auto part = detail::trim(s.substr(start, end - start));
        if (!part.empty()) {
            out.emplace_back(part);
        }
        start = end + 1;
    }
    return out;
}

LatLon midpoint(const LatLon &a, const LatLon &b)
{
    return {(a.lat + b.lat) / 2.0, (a.lon + b.lon) / 2.0};
}

// Builds one Airport from its rows.
class AirportBuilder {
public:
    // Parses the 1/16/17 header row; false if `line` is not one.
    bool start(std::string_view line)
    {
        Fields f(line);
        const auto code = toInt(f.next());
        if (!code || (*code != 1 && *code != 16 && *code != 17)) {
            return false;
        }
        Row r(f);
        apt_.rowCode = *code;
        apt_.elevationFt = r.num();
        f.skip(2); // deprecated
        apt_.ident = std::string(r.word());
        apt_.name = r.rest();
        return r.ok();
    }

    // Adds one row; false when the row ends this airport (next header or 99).
    bool add(std::string_view line)
    {
        Fields f(line);
        const auto code = toInt(f.next());
        if (!code) {
            return true; // blank or junk line
        }
        if (*code >= 111 && *code <= 116) {
            node(*code, f);
            prevCode_ = *code;
            return true;
        }
        endShape();

        bool more = true;
        switch (*code) {
        case 1:
        case 16:
        case 17:
        case 99:   more = false; break;
        case 100:  runway(f); break;
        case 101:  waterway(f); break;
        case 102:  helipad(f); break;
        case 110:  pavement(f); break;
        case 120:  shape_ = Shape::Linear; apt_.linearFeatures.push_back({std::string(f.rest()), {}}); break;
        case 130:  shape_ = Shape::Boundary; apt_.boundaries.push_back({std::string(f.rest()), {}}); break;
        case 1201: taxiNode(f); break;
        case 1202: taxiEdge(f); break;
        case 1204: activeZone(f); break;
        case 1300: startup(f); break;
        case 1301: startupMeta(f); break;
        case 15:   legacyStartup(f); break;
        case 20:   sign(f); break;
        case 1302: metadata(f); break;
        default:
            if ((*code >= 50 && *code <= 56) || (*code >= 1050 && *code <= 1056)) {
                frequency(*code, f);
            }
            break;
        }
        prevCode_ = *code;
        return more;
    }

    Airport finish()
    {
        endShape();
        auto lat = apt_.metadata.find("datum_lat");
        auto lon = apt_.metadata.find("datum_lon");
        std::optional<double> dLat, dLon;
        if (lat != apt_.metadata.end() && lon != apt_.metadata.end()) {
            dLat = toDouble(lat->second);
            dLon = toDouble(lon->second);
        }
        if (dLat && dLon) {
            apt_.reference = {*dLat, *dLon};
            apt_.hasReference = true;
        } else if (firstCentre_) {
            apt_.reference = *firstCentre_;
            apt_.hasReference = true;
        }
        return std::move(apt_);
    }

private:
    enum class Shape { None, Pavement, Linear, Boundary };

    void setFirstCentre(const LatLon &p)
    {
        if (!firstCentre_) {
            firstCentre_ = p;
        }
    }

    // --- runways -----------------------------------------------------------

    void runway(Fields &f)
    {
        Row r(f);
        Runway rwy;
        rwy.type = RunwayType::Land;
        rwy.widthM = r.num();
        rwy.surface = r.integer();
        rwy.shoulder = r.integer();
        rwy.smoothness = r.num();
        rwy.centreLights = r.integer() != 0;
        rwy.edgeLights = r.integer();
        rwy.distanceSigns = r.integer() != 0;
        for (auto &end : rwy.ends) {
            end.name = std::string(r.word());
            end.threshold = r.latLon();
            end.displacedM = r.num();
            end.overrunM = r.num();
            end.markings = r.integer();
            end.approachLights = r.integer();
            end.tdzLights = r.integer() != 0;
            end.reil = r.integer();
        }
        if (r.ok()) {
            setFirstCentre(midpoint(rwy.ends[0].threshold, rwy.ends[1].threshold));
            apt_.runways.push_back(std::move(rwy));
        }
    }

    void waterway(Fields &f)
    {
        Row r(f);
        Runway rwy;
        rwy.type = RunwayType::Water;
        rwy.surface = 13;
        rwy.widthM = r.num();
        rwy.buoys = r.integer() != 0;
        for (auto &end : rwy.ends) {
            end.name = std::string(r.word());
            end.threshold = r.latLon();
        }
        if (r.ok()) {
            setFirstCentre(midpoint(rwy.ends[0].threshold, rwy.ends[1].threshold));
            apt_.runways.push_back(std::move(rwy));
        }
    }

    void helipad(Fields &f)
    {
        Row r(f);
        Helipad h;
        h.name = std::string(r.word());
        h.centre = r.latLon();
        h.headingDeg = r.num();
        h.lengthM = r.num();
        h.widthM = r.num();
        h.surface = r.optInteger(0);
        h.markings = r.optInteger(0);
        h.shoulder = r.optInteger(0);
        h.smoothness = r.optNum(0.25);
        h.edgeLights = r.optInteger(0);
        if (r.ok()) {
            setFirstCentre(h.centre);
            apt_.helipads.push_back(std::move(h));
        }
    }

    // --- pavements, linear features, boundaries ----------------------------

    void pavement(Fields &f)
    {
        Pavement p;
        p.surface = toInt(f.next()).value_or(0);
        p.smoothness = toDouble(f.next()).value_or(0.25);
        p.textureHeadingDeg = toDouble(f.next()).value_or(0.0);
        p.name = std::string(f.rest());
        apt_.pavements.push_back(std::move(p));
        shape_ = Shape::Pavement;
    }

    void node(int code, Fields &f)
    {
        if (shape_ == Shape::None) {
            return; // node row outside a 110/120/130 block
        }
        Row r(f);
        PathNode n;
        n.pos = r.latLon();
        if (code == 112 || code == 114 || code == 116) {
            n.control = r.latLon();
        }
        if (!r.ok()) {
            return;
        }
        // Optional attributes: line types 1..99, light types 100+
        for (auto attr = toInt(f.next()); attr; attr = toInt(f.next())) {
            (*attr >= 100 ? n.lightType : n.lineType) = *attr;
        }
        path_.nodes.push_back(n);

        if (code == 113 || code == 114) {
            flushPath(true);
        } else if (code == 115 || code == 116) {
            flushPath(false);
        }
    }

    void flushPath(bool closed)
    {
        if (path_.nodes.size() < 2) {
            path_ = {}; // a single stray node is not a usable path
            return;
        }
        path_.closed = closed;
        switch (shape_) {
        case Shape::Pavement: apt_.pavements.back().rings.push_back(std::move(path_)); break;
        case Shape::Linear:   apt_.linearFeatures.back().paths.push_back(std::move(path_)); break;
        case Shape::Boundary: apt_.boundaries.back().rings.push_back(std::move(path_)); break;
        case Shape::None:     break;
        }
        path_ = {};
    }

    void endShape()
    {
        flushPath(false); // unterminated path: keep what we have, as open chain
        shape_ = Shape::None;
    }

    // --- taxi network ------------------------------------------------------

    void taxiNode(Fields &f)
    {
        Row r(f);
        TaxiNode n;
        n.pos = r.latLon();
        const auto usage = r.word();
        n.id = r.integer();
        n.name = r.rest();
        if (usage == "dest") {
            n.usage = TaxiNodeUsage::Dest;
        } else if (usage == "init") {
            n.usage = TaxiNodeUsage::Init;
        } else if (usage == "junc") {
            n.usage = TaxiNodeUsage::Junction;
        }
        if (r.ok()) {
            apt_.taxiNodes.push_back(std::move(n));
        }
    }

    void taxiEdge(Fields &f)
    {
        Row r(f);
        TaxiEdge e;
        e.from = r.integer();
        e.to = r.integer();
        e.oneWay = r.word() == "oneway";
        const auto type = r.word();
        e.name = r.rest();
        if (type == "runway") {
            e.isRunway = true;
        } else if (type.starts_with("taxiway_") && type.size() == 9) {
            e.widthClass = type[8];
        }
        if (r.ok()) {
            apt_.taxiEdges.push_back(std::move(e));
        }
    }

    void activeZone(Fields &f)
    {
        if (apt_.taxiEdges.empty() || (prevCode_ != 1202 && prevCode_ != 1204)) {
            return;
        }
        Row r(f);
        const auto kind = r.word();
        ActiveZone z;
        z.runways = splitWords(r.rest(), ',');
        if (kind == "arrival") {
            z.kind = ActiveZoneKind::Arrival;
        } else if (kind == "departure") {
            z.kind = ActiveZoneKind::Departure;
        } else if (kind == "ils") {
            z.kind = ActiveZoneKind::Ils;
        } else {
            return;
        }
        if (r.ok() && !z.runways.empty()) {
            apt_.taxiEdges.back().activeZones.push_back(std::move(z));
        }
    }

    // --- startup locations -------------------------------------------------

    void startup(Fields &f)
    {
        Row r(f);
        StartupLocation s;
        s.pos = r.latLon();
        s.headingDeg = r.num();
        const auto type = r.word();
        s.aircraftTypes = std::string(r.word());
        s.name = r.rest();
        if (type == "gate") {
            s.type = StartupType::Gate;
        } else if (type == "hangar") {
            s.type = StartupType::Hangar;
        } else if (type == "tie_down") {
            s.type = StartupType::TieDown;
        }
        if (r.ok()) {
            apt_.startupLocations.push_back(std::move(s));
        } else {
            prevCode_ = 0; // so a following 1301 is not attached to the wrong gate
        }
    }

    void startupMeta(Fields &f)
    {
        if (apt_.startupLocations.empty() || prevCode_ != 1300) {
            return;
        }
        auto &s = apt_.startupLocations.back();
        const auto width = f.next();
        if (width.size() == 1) {
            s.widthClass = width[0];
        }
        s.operationType = std::string(f.next());
        s.airlines = splitWords(f.rest());
    }

    void legacyStartup(Fields &f)
    {
        Row r(f);
        StartupLocation s;
        s.pos = r.latLon();
        s.headingDeg = r.num();
        s.name = r.rest();
        if (r.ok()) {
            apt_.startupLocations.push_back(std::move(s));
        }
    }

    // --- misc --------------------------------------------------------------

    void frequency(int code, Fields &f)
    {
        Row r(f);
        const int value = r.integer();
        const std::string name = r.rest();
        if (!r.ok() || value <= 0) {
            return;
        }
        const bool legacy = code < 1000; // 50-56: units of 10 kHz
        Frequency fr;
        fr.type = static_cast<FrequencyType>(legacy ? code - 50 : code - 1050);
        fr.kHz = static_cast<std::uint32_t>(legacy ? value * 10 : value);
        fr.name = name;
        apt_.frequencies.push_back(std::move(fr));
    }

    void sign(Fields &f)
    {
        Row r(f);
        Sign s;
        s.pos = r.latLon();
        s.headingDeg = r.num();
        r.integer(); // reserved
        s.size = r.integer();
        s.text = r.rest();
        if (r.ok() && !s.text.empty()) {
            apt_.signs.push_back(std::move(s));
        }
    }

    void metadata(Fields &f)
    {
        const auto key = f.next();
        if (!key.empty()) {
            apt_.metadata.insert_or_assign(std::string(key), std::string(f.rest()));
        }
    }

    Airport               apt_;
    Shape                 shape_ = Shape::None;
    Path                  path_;
    int                   prevCode_ = 0;
    std::optional<LatLon> firstCentre_;
};

} // namespace

std::optional<Airport> parseAirport(const std::filesystem::path &aptDat, std::uint64_t offset)
{
    AirportBuilder builder;
    bool started = false;
    const bool read = detail::forEachLine(aptDat, [&](std::string_view line, std::uint64_t) {
        if (!started) {
            started = builder.start(line);
            return started; // no header at offset -> stop
        }
        return builder.add(line);
    }, {.startOffset = offset, .chunkSize = 64 * 1024}); // most airports are a few KB

    if (!read || !started) {
        return std::nullopt;
    }
    return builder.finish();
}

std::optional<Airport> parseAirportText(std::string_view text)
{
    AirportBuilder builder;
    bool started = false;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        const std::string_view line = text.substr(0, nl);
        text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);

        if (!started) {
            started = builder.start(line);
        } else if (!builder.add(line)) {
            break;
        }
    }
    if (!started) {
        return std::nullopt;
    }
    return builder.finish();
}

} // namespace aptdat
