#pragma once

// Whitespace-separated field access and locale-independent number parsing
// for apt.dat style rows. Internal header; not part of the public API.

#include <charconv>
#include <optional>
#include <string_view>

namespace aptdat::detail {

inline bool isBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline std::string_view trim(std::string_view s)
{
    while (!s.empty() && isBlank(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && isBlank(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

// Sequential reader over the fields of one line.
class Fields {
public:
    explicit Fields(std::string_view line) : rest_(line) {}

    // Next field, or empty view when the line is exhausted.
    std::string_view next()
    {
        std::size_t i = 0;
        while (i < rest_.size() && isBlank(rest_[i])) {
            ++i;
        }
        std::size_t j = i;
        while (j < rest_.size() && !isBlank(rest_[j])) {
            ++j;
        }
        std::string_view field = rest_.substr(i, j - i);
        rest_.remove_prefix(j);
        return field;
    }

    // Skips n fields; false if the line ended first.
    bool skip(int n)
    {
        for (int k = 0; k < n; ++k) {
            if (next().empty()) {
                return false;
            }
        }
        return true;
    }

    // Remainder of the line, trimmed (e.g. airport names containing spaces).
    std::string_view rest() const { return trim(rest_); }

private:
    std::string_view rest_;
};

inline std::optional<int> toInt(std::string_view s)
{
    int v = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || p != s.data() + s.size()) {
        return std::nullopt;
    }
    return v;
}

inline std::optional<double> toDouble(std::string_view s)
{
    if (s.empty()) {
        return std::nullopt;
    }
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    double v = 0.0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || p != s.data() + s.size()) {
        return std::nullopt;
    }
    return v;
#else
    // Fallback for standard libraries without floating point from_chars
    // (older Apple libc++). Locale independent; [-+]digits[.digits][e[-+]digits]
    std::size_t i = 0;
    bool neg = false;
    if (s[i] == '-' || s[i] == '+') {
        neg = s[i] == '-';
        ++i;
    }
    double v = 0.0;
    bool any = false;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i, any = true) {
        v = v * 10.0 + (s[i] - '0');
    }
    if (i < s.size() && s[i] == '.') {
        double scale = 0.1;
        for (++i; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i, any = true, scale *= 0.1) {
            v += (s[i] - '0') * scale;
        }
    }
    if (!any) {
        return std::nullopt;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::string_view ex = s.substr(i + 1);
        if (!ex.empty() && ex.front() == '+') {
            ex.remove_prefix(1);
        }
        auto e = toInt(ex);
        if (!e) {
            return std::nullopt;
        }
        double f = 1.0;
        for (int k = 0; k < (*e < 0 ? -*e : *e); ++k) {
            f *= 10.0;
        }
        v = *e < 0 ? v / f : v * f;
        i = s.size();
    }
    if (i != s.size()) {
        return std::nullopt;
    }
    return neg ? -v : v;
#endif
}

} // namespace aptdat::detail
