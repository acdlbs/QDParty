// Bounds-checked little-endian reading and writing. Packets come from other PCs, so a reader never trusts
// a length: any overrun sets `ok` to false and every later read returns zero.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace qdp {
using Bytes = std::vector<uint8_t>;

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
};

class Writer {
public:
    Bytes out;
    template <class T> void num(T v) {
        static_assert(std::is_arithmetic_v<T>);
        const auto at = out.size();
        out.resize(at + sizeof(T));
        std::memcpy(out.data() + at, &v, sizeof(T));
    }
    void vec(Vec3 v) { num(v.x); num(v.y); num(v.z); }
    void str(const std::string& s, size_t max) {
        const size_t n = s.size() < max ? s.size() : max;
        num(static_cast<uint8_t>(n));
        out.insert(out.end(), s.begin(), s.begin() + static_cast<std::ptrdiff_t>(n));
    }
    void raw(std::span<const uint8_t> b) { out.insert(out.end(), b.begin(), b.end()); }
};

class Reader {
public:
    explicit Reader(std::span<const uint8_t> data) : d(data) {}
    bool ok = true;

    template <class T> T num() {
        static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>);
        T v{};
        if (!ok || d.size() - at < sizeof(T)) { ok = false; return T{}; }
        std::memcpy(&v, d.data() + at, sizeof(T));
        at += sizeof(T);
        if constexpr (std::is_floating_point_v<T>)
            if (!std::isfinite(v)) { ok = false; return T{}; }
        return v;
    }
    Vec3 vec() { Vec3 v; v.x = num<float>(); v.y = num<float>(); v.z = num<float>(); return v; }
    std::string str(size_t max) {
        const size_t n = num<uint8_t>();
        if (!ok || n > max || d.size() - at < n) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(d.data() + at), n);
        at += n;
        return s;
    }
    std::span<const uint8_t> rest() { auto r = d.subspan(at); at = d.size(); return r; }
    bool done() const { return ok && at == d.size(); }

private:
    std::span<const uint8_t> d;
    size_t at = 0;
};
} // namespace qdp
