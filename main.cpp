#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#include <array>
#include <span>

namespace sjtu {
using sv_t = std::string_view;

struct format_error : std::exception {
    const char *msg;
    format_error(const char *m = "invalid format") : msg(m) {}
    const char *what() const noexcept override { return msg; }
};

struct format_info {
    inline static constexpr auto npos = static_cast<std::size_t>(-1);
    std::size_t position;
    std::size_t consumed;
};

template <typename... Args>
struct format_string {
public:
    consteval format_string(const char *fmt) : fmt_str(fmt) {
        compile_time_format_check<Args...>(fmt_str, fmt_idx);
    }
    constexpr auto get_format() const -> std::string_view { return fmt_str; }
    constexpr auto get_index() const -> std::span<const format_info> { return fmt_idx; }

private:
    inline static constexpr auto Nm = sizeof...(Args);
    std::string_view fmt_str;
    std::array<format_info, Nm> fmt_idx{};
};

consteval auto find_specifier(sv_t &fmt) -> bool {
    do {
        if (const auto next = fmt.find('%'); next == sv_t::npos) {
            return false;
        } else if (next + 1 == fmt.size()) {
            throw format_error{"missing specifier after '%'"};
        } else if (fmt[next + 1] == '%') {
            fmt.remove_prefix(next + 2);
        } else {
            fmt.remove_prefix(next + 1);
            return true;
        }
    } while (true);
}

// type traits

template <typename T>
struct is_string_like : std::false_type {};

template <>
struct is_string_like<std::string> : std::true_type {};

template <>
struct is_string_like<std::string_view> : std::true_type {};

template <>
struct is_string_like<const char *> : std::true_type {};

template <>
struct is_string_like<char *> : std::true_type {};

template <typename T>
struct is_vector : std::false_type {};

template <typename T, typename A>
struct is_vector<std::vector<T, A>> : std::true_type {};

// compile-time checker

template <typename T>
consteval void check_one(sv_t &fmt, std::span<format_info> idx, std::size_t &n) {
    while (true) {
        auto pos = fmt.find('%');
        if (pos == sv_t::npos) {
            idx[n++] = {format_info::npos, 0};
            return;
        }
        if (pos + 1 == fmt.size()) throw format_error{"missing specifier after '%'"};
        if (fmt[pos + 1] == '%') {
            fmt.remove_prefix(pos + 2);
            continue;
        }
        char c = fmt[pos + 1];
        bool ok = false;
        if constexpr (is_string_like<T>::value) {
            ok = (c == 's' || c == '_');
        } else if constexpr (std::is_integral_v<T>) {
            ok = (c == 'd' || c == 'u' || c == '_');
        } else if constexpr (is_vector<T>::value) {
            ok = (c == '_');
        } else {
            ok = (c == '_');
        }
        if (!ok) throw format_error{"invalid specifier"};
        idx[n++] = {static_cast<std::size_t>(pos), 1};
        fmt.remove_prefix(pos + 2);
        return;
    }
}

template <typename... Args>
consteval auto compile_time_format_check(sv_t fmt, std::span<format_info> idx) -> void {
    std::size_t n = 0;
    (check_one<Args>(fmt, idx, n), ...);
    // ensure no extra unescaped specifiers remain
    while (true) {
        auto p = fmt.find('%');
        if (p == sv_t::npos) break;
        if (p + 1 == fmt.size()) throw format_error{"missing specifier after '%'"};
        if (fmt[p + 1] == '%') { fmt.remove_prefix(p + 2); continue; }
        throw format_error{"too many specifiers"};
    }
}

// default formatting for %_

template <typename T>
static void format_default(std::ostream &os, const T &v);

static void format_default(std::ostream &os, const std::string &v) { os << v; }
static void format_default(std::ostream &os, std::string_view v) { os << v; }
static void format_default(std::ostream &os, const char *v) { os << v; }
static void format_default(std::ostream &os, char *v) { os << v; }

template <typename T>
static void format_default(std::ostream &os, const std::vector<T> &vec) {
    os << '[';
    for (size_t i = 0; i < vec.size(); ++i) {
        if (i) os << ',';
        format_default(os, vec[i]);
    }
    os << ']';
}

template <typename T>
static void format_default(std::ostream &os, const T &v) {
    if constexpr (std::is_signed_v<T> && std::is_integral_v<T>) {
        os << static_cast<long long>(v);
    } else if constexpr (std::is_unsigned_v<T> && std::is_integral_v<T>) {
        os << static_cast<unsigned long long>(v);
    } else {
        os << v;
    }
}

// runtime printing helpers

template <typename T>
static void print_by_spec(std::ostream &os, char c, const T &v) {
    if (c == '_') {
        format_default(os, v);
    } else if (c == 's') {
        if constexpr (is_string_like<T>::value) {
            format_default(os, v);
        } else {
            static_assert(is_string_like<T>::value, "Type not allowed with %s");
        }
    } else if (c == 'd') {
        if constexpr (std::is_integral_v<T>) {
            os << static_cast<long long>(v);
        } else {
            static_assert(std::is_integral_v<T>, "Type not allowed with %d");
        }
    } else if (c == 'u') {
        if constexpr (std::is_integral_v<T>) {
            os << static_cast<unsigned long long>(v);
        } else {
            static_assert(std::is_integral_v<T>, "Type not allowed with %u");
        }
    }
}

static void vprintf_impl(std::ostream &os, std::string_view fmt) {
    size_t i = 0;
    while (i < fmt.size()) {
        auto p = fmt.find('%', i);
        if (p == std::string_view::npos) {
            os << fmt.substr(i);
            return;
        }
        os << fmt.substr(i, p - i);
        if (p + 1 < fmt.size() && fmt[p + 1] == '%') {
            os << '%';
            i = p + 2;
        } else {
            // stray specifier without arg; print literally
            if (p + 1 < fmt.size()) {
                os << '%';
                os << fmt[p + 1];
                i = p + 2;
            } else {
                i = p + 1;
            }
        }
    }
}

template <typename First, typename... Rest>
static void vprintf_impl(std::ostream &os, std::string_view fmt, const First &first, const Rest &...rest) {
    size_t i = 0;
    while (true) {
        auto p = fmt.find('%', i);
        if (p == std::string_view::npos) {
            os << fmt.substr(i);
            return; // extra args ignored (shouldn't happen due to check)
        }
        os << fmt.substr(i, p - i);
        if (p + 1 >= fmt.size()) return; // malformed
        char c = fmt[p + 1];
        if (c == '%') {
            os << '%';
            i = p + 2;
            continue;
        }
        print_by_spec(os, c, first);
        vprintf_impl(os, fmt.substr(p + 2), rest...);
        return;
    }
}

// public interface

template <typename... Args>
using format_string_t = format_string<std::decay_t<Args>...>;

template <typename... Args>
inline auto printf(format_string_t<Args...> fmt, const Args &...args) -> void {
    vprintf_impl(std::cout, fmt.get_format(), args...);
}

} // namespace sjtu

int main() {
    // No specific I/O defined; produce no output.
    return 0;
}
