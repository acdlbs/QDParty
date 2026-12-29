// Developer builds only (QDP_DEV): writes the loaded Blueprint classes' functions out in readable form, to learn how the
// game does something. What it writes is the game's content: never publish it.
#ifdef QDP_DEV
#include "reflect.hpp"
#include <Unreal/FFrame.hpp>
#include <Unreal/UObjectArray.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>

namespace qdp {
namespace {
struct Script { const uint8_t* data; int32 num, max; };
std::string narrow(const StringType& s) { std::string o; for (auto c : s) o += c < 128 ? static_cast<char>(c) : '?'; return o; }

class Reader27 { // Kismet bytecode as UE 4.27 keeps it in memory
public:
    explicit Reader27(const Script& s) : d(s.data), n(static_cast<size_t>(s.num)) {}
    size_t at = 0;
    bool more() const { return at < n; }
    std::string expr() {
        if (++depth > 200) throw std::runtime_error("too deep");
        const std::string s = read();
        --depth;
        return s;
    }
private:
    const uint8_t* d; size_t n; int depth = 0;
    template <class T> T num() { if (at + sizeof(T) > n) throw std::runtime_error("end"); T v; std::memcpy(&v, d + at, sizeof v); at += sizeof v; return v; }
    std::string field() { auto* p = num<FProperty*>(); return p ? narrow(p->GetName()) : "null"; }
    std::string object() { auto* o = num<UObject*>(); return o ? narrow(o->GetName()) : "null"; }
    std::string name() { const auto a = num<uint32_t>(); num<uint32_t>(); const auto c = num<uint32_t>(); FName f; static_assert(sizeof f == 8); const uint32_t raw[2]{a, c}; std::memcpy(&f, raw, 8); return narrow(f.ToString()); }
    std::string until(uint8_t end) { std::string s; while (d[at] != end) { if (!s.empty()) s += ", "; s += expr(); } ++at; return s; }
    std::string read() {
        const auto op = num<uint8_t>();
        auto two = [&](const char* mid) { const auto a = expr(); return a + mid + expr(); };
        switch (op) {
        case 0x00: case 0x01: case 0x02: case 0x48: case 0x6C: { const auto f = field(); return op == 1 ? "this." + f : f; }
        case 0x04: return "return " + expr();
        case 0x06: return std::format("goto {}", num<uint32_t>());
        case 0x07: { const auto to = num<uint32_t>(); return "if !(" + expr() + std::format(") goto {}", to); }
        case 0x09: num<uint16_t>(); num<uint8_t>(); return "assert " + expr();
        case 0x0B: return "nothing";
        case 0x0F: field(); return two(" = ");
        case 0x12: case 0x19: case 0x1A: { const auto o = expr(); num<uint32_t>(); num<void*>(); return o + "." + expr(); }
        case 0x13: case 0x2E: case 0x52: case 0x54: case 0x55: { const auto c = object(); return "cast<" + c + ">(" + expr() + ")"; }
        case 0x14: case 0x43: case 0x44: case 0x5F: case 0x60: return two(" = ");
        case 0x15: return "endparm";
        case 0x17: return "this";
        case 0x18: num<uint32_t>(); return expr();
        case 0x1B: case 0x45: { const auto f = name(); return f + "(" + until(0x16) + ")"; }
        case 0x1C: case 0x46: case 0x68: { const auto f = object(); return f + "(" + until(0x16) + ")"; }
        case 0x63: { const auto f = object(); const auto on = expr(); return on + ".broadcast(" + until(0x16) + ")"; }
        case 0x1D: return std::to_string(num<int32_t>());
        case 0x1E: return std::format("{}", num<float>());
        case 0x1F: { std::string s = "\""; while (d[at]) s += static_cast<char>(d[at++]); ++at; return s + "\""; }
        case 0x34: { std::string s = "\""; while (const auto c = num<uint16_t>()) s += static_cast<char>(c); return s + "\""; }
        case 0x20: { auto* o = num<UObject*>(); return o ? "@" + narrow(o->GetName()) : "null"; }
        case 0x21: return "'" + name() + "'";
        case 0x22: case 0x23: { const auto a = num<float>(), b = num<float>(), c = num<float>(); return std::format("({},{},{})", a, b, c); }
        case 0x24: case 0x2C: return std::to_string(num<uint8_t>());
        case 0x25: return "0"; case 0x26: return "1"; case 0x27: return "true"; case 0x28: return "false";
        case 0x29: switch (num<uint8_t>()) { case 0: return "text()"; case 1: { const auto s = expr(); expr(); expr(); return "text " + s; } case 2: case 3: return "text " + expr(); case 4: { num<void*>(); expr(); return "text " + expr(); } default: throw std::runtime_error("text"); }
        case 0x2A: case 0x2D: return "null";
        case 0x2B: at += 40; return "transform";
        case 0x2F: { const auto s = object(); num<int32_t>(); return s + "{" + until(0x30) + "}"; }
        case 0x31: { const auto a = expr(); return a + " = [" + until(0x32) + "]"; }
        case 0x33: return "&" + field();
        case 0x35: case 0x36: return std::to_string(num<int64_t>());
        case 0x38: num<uint8_t>(); return expr();
        case 0x39: { const auto a = expr(); num<int32_t>(); return a + " = {" + until(0x3A) + "}"; }
        case 0x3B: { const auto a = expr(); num<int32_t>(); return a + " = {" + until(0x3C) + "}"; }
        case 0x3D: field(); num<int32_t>(); return "{" + until(0x3E) + "}";
        case 0x3F: field(); field(); num<int32_t>(); return "{" + until(0x40) + "}";
        case 0x65: field(); num<int32_t>(); return "[" + until(0x66) + "]";
        case 0x42: { const auto f = field(); return expr() + "." + f; }
        case 0x4B: return "delegate " + name();
        case 0x4C: return std::format("push {}", num<uint32_t>());
        case 0x4D: return "pop";
        case 0x4E: return "goto " + expr();
        case 0x4F: return "if !(" + expr() + ") pop";
        case 0x50: return "breakpoint";
        case 0x51: case 0x67: case 0x6D: return expr();
        case 0x53: return "end";
        case 0x5A: case 0x5E: return "trace";
        case 0x5B: return std::format("offset {}", num<uint32_t>());
        case 0x5C: return two(" += ");
        case 0x5D: return "clear " + expr();
        case 0x61: { const auto f = name(); const auto a = expr(); return a + " = bind(" + expr() + "." + f + ")"; }
        case 0x62: return two(" -= ");
        case 0x64: { const auto f = field(); return "frame." + f + " = " + expr(); }
        case 0x69: { const auto k = num<uint16_t>(); num<uint32_t>(); std::string s = "switch(" + expr() + "){"; for (int i = 0; i < k; ++i) { s += expr(); num<uint32_t>(); s += ": " + expr() + "; "; } return s + "else " + expr() + "}"; }
        case 0x6A: if (num<uint8_t>() == 4) name(); return "event";
        case 0x6B: { const auto a = expr(); return a + "[" + expr() + "]"; }
        default: throw std::runtime_error(std::format("opcode {:02X}", op));
        }
    }
};

std::string value(FProperty* f, UObject* o) {
    const auto kind = f->GetClass().GetName();
    const auto* at = f->ContainerPtrToValuePtr<uint8_t>(o);
    if (kind == STR("FloatProperty")) return std::format("{}", *reinterpret_cast<const float*>(at));
    if (kind == STR("IntProperty")) return std::to_string(*reinterpret_cast<const int32_t*>(at));
    if (kind == STR("BoolProperty")) return *at ? "true" : "false";
    if (kind == STR("ByteProperty") || kind == STR("EnumProperty")) return std::to_string(*at);
    if (kind == STR("NameProperty")) return "'" + narrow(reinterpret_cast<const FName*>(at)->ToString()) + "'";
    if (kind == STR("ObjectProperty") || kind == STR("ClassProperty")) { auto* v = *reinterpret_cast<UObject* const*>(at); return v ? "@" + narrow(v->GetFullName()) : "null"; }
    if (kind == STR("ArrayProperty")) return std::format("array of {}", reinterpret_cast<const Script*>(at)->num);
    return "";
}
} // namespace

// Every Blueprint class now loaded, a file each. Returns how many were written.
int dissect(const std::filesystem::path& folder, const std::vector<std::string>& load, const std::function<UObject*(const TCHAR*)>& loadAsset) {
    for (const auto& p : load) loadAsset(StringType(p.begin(), p.end()).c_str());
    std::error_code e; std::filesystem::create_directories(folder, e);
    int written = 0;
    std::ofstream data(folder / "_data.txt"), native(folder / "_native.txt");
    for (int32_t i = 0; i < FUObjectArray::GetNumElements(); ++i) {
        auto* item = FUObjectArray::IndexToObject(i);
        if (!item || item->IsUnreachable()) continue;
        auto* o = static_cast<UObject*>(item->GetUObject());
        if (!o || !o->GetClassPrivate()) continue;
        const auto kind = o->GetClassPrivate()->GetName();
        const auto full = narrow(o->GetFullName());
        if (kind == STR("Function") && full.find(" /Script/") != std::string::npos && full.find("/Script/Engine.") == std::string::npos && full.find("/Script/UMG.") == std::string::npos) {
            native << full.substr(full.find('/')) << "(";
            for (FProperty* a : TFieldRange<FProperty>(static_cast<UFunction*>(o), EFieldIterationFlags::None)) native << narrow(a->GetName()) << ":" << narrow(a->GetClass().GetName()) << a->GetSize() << " ";
            native << ")\n";
        }
        if (full.find(" /Game/") == std::string::npos) continue;
        const bool blueprint = kind == STR("BlueprintGeneratedClass") || kind == STR("WidgetBlueprintGeneratedClass") || kind == STR("AnimBlueprintGeneratedClass");
        if (!blueprint) {
            if (kind.find(STR("_C")) == StringType::npos || narrow(o->GetClassPrivate()->GetFullName()).find("Data") == std::string::npos || full.find('.') == std::string::npos || full.find(':') != std::string::npos) continue;
            data << "#### " << full << "\n"; // a data asset: its values
            for (UStruct* c = o->GetClassPrivate(); c; c = c->GetSuperStruct()) for (FProperty* f : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) data << "  " << narrow(f->GetName()) << " = " << value(f, o) << "\n";
            continue;
        }
        const auto name = narrow(o->GetName());
        const auto path = folder / (name + ".txt");
        if (std::filesystem::exists(path, e)) continue;
        std::ofstream out(path);
        auto* c = static_cast<UClass*>(o);
        out << "== " << full << "\n   from " << (c->GetSuperStruct() ? narrow(c->GetSuperStruct()->GetFullName()) : "") << "\n";
        UObject* cdo = c->GetClassDefaultObject();
        for (FProperty* f : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) out << "  ." << narrow(f->GetName()) << " : " << narrow(f->GetClass().GetName()) << " = " << (cdo ? value(f, cdo) : "") << "\n";
        for (UFunction* f : TFieldRange<UFunction>(c, EFieldIterationFlags::None)) {
            out << "\nfunction " << narrow(f->GetName()) << "(";
            for (FProperty* a : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) if (a->HasAnyPropertyFlags(CPF_Parm)) out << (a->HasAnyPropertyFlags(CPF_OutParm) ? "out " : "") << narrow(a->GetName()) << ", ";
            out << ")\n";
            const auto& s = *reinterpret_cast<const Script*>(reinterpret_cast<const uint8_t*>(f) + 0x60); // UStruct::Script in 4.27
            if (!s.data || s.num <= 0 || s.num > 4'000'000) continue;
            Reader27 r(s);
            try { while (r.more()) { const auto at = r.at; out << std::format("  {:5} ", at) << r.expr() << "\n"; } }
            catch (const std::exception& x) { out << "  !! " << x.what() << " at " << r.at << "\n"; }
        }
        ++written;
    }
    return written;
}
} // namespace qdp
#endif
