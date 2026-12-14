#include "lang.h"

#include <windows.h>

#include <fstream>
#include <sstream>
#include <unordered_map>

#include "../core/core.h"
#include "../render/gfx.h"

namespace lang {
namespace {

std::vector<Language> g_langs;
std::string g_current = "en";
bool g_rtl;
std::unordered_map<std::string, std::wstring> g_table;           // English -> translation
std::unordered_map<const char*, std::wstring> g_cache;           // by the literal's address
std::unordered_map<std::string, std::wstring> g_english;          // English, widened once

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::wstring folder() { return jm::modDir() + L"\\JokerMenu\\lang"; }

bool readFile(const std::string& code, std::wstring* name, std::unordered_map<std::string, std::wstring>* table) {
    std::ifstream f(folder() + L"\\" + jm::wide(code) + L".txt", std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string all = ss.str();
    if (all.size() >= 3 && all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);
    std::istringstream in(all);
    std::string line;
    int bad = 0;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (t.rfind("language:", 0) == 0) {
            if (name) *name = jm::wide(trim(t.substr(9)));
            continue;
        }
        size_t eq = t.find(" = ");
        if (eq == std::string::npos) continue;
        std::string k = trim(t.substr(0, eq)), v = trim(t.substr(eq + 3));
        if (k.empty() || v.empty()) continue;
        auto holes = [](const std::string& s) { size_t n = 0, p = 0; while ((p = s.find("{}", p)) != std::string::npos) n++, p += 2; return n; };
        if (holes(k) != holes(v)) { bad++; continue; }
        if (table) (*table)[k] = jm::wide(v);
    }
    if (bad && table) jm::log("lang %s: %d lines skipped (their {} count differs)", code.c_str(), bad);
    return true;
}

}  // namespace

void load() {
    g_langs.clear();
    g_langs.push_back({"en", L"English"});
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((folder() + L"\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring file = fd.cFileName;
            std::string code = jm::utf8(file.substr(0, file.size() - 4));
            if (code == "en") continue;
            std::wstring name = jm::wide(code);
            if (readFile(code, &name, nullptr)) g_langs.push_back({code, name});
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

const std::vector<Language>& available() { return g_langs; }

bool select(const std::string& code) {
    g_table.clear();
    g_cache.clear();
    g_current = "en";
    g_rtl = false;
    if (code == "en") return true;
    std::wstring name;
    if (!readFile(code, &name, &g_table)) return false;
    g_current = code;
    g_rtl = gfx::isRtl(name);
    jm::log("language %s: %zu texts", code.c_str(), g_table.size());
    return true;
}

const std::string& current() { return g_current; }
bool rtl() { return g_rtl; }

const std::wstring& tr(const char* en) {
    auto c = g_cache.find(en);
    if (c != g_cache.end()) return c->second;
    auto it = g_table.find(en);
    if (it != g_table.end()) return g_cache[en] = it->second;
    auto e = g_english.find(en);
    if (e == g_english.end()) e = g_english.emplace(en, jm::wide(en)).first;
    return g_cache[en] = e->second;
}

std::wstring trf(const char* en, const std::wstring& a, const std::wstring& b) {
    std::wstring s = tr(en);
    size_t p = s.find(L"{}");
    if (p != std::wstring::npos) {
        s.replace(p, 2, a);
        p = s.find(L"{}", p + a.size());
        if (p != std::wstring::npos) s.replace(p, 2, b);
    }
    return s;
}

}  // namespace lang
