// Languages: English is built in (the keys themselves); every other language is a UTF-8 file
// JokerMenu\lang\<code>.txt beside JokerMenu.dll:
//     language: العربية
//     English text = translation
// A line that does not translate a key leaves that text in English.
#pragma once
#include <string>
#include <vector>

namespace lang {

struct Language {
    std::string code;   // "en", "ar", "tr", ...
    std::wstring name;  // as the file names it
};

void load();                              // reads the lang folder
const std::vector<Language>& available(); // English first
bool select(const std::string& code);     // false: no such language (English stays)
const std::string& current();
bool rtl();                               // the selected language is written right to left

const std::wstring& tr(const char* english);
std::wstring trf(const char* english, const std::wstring& a, const std::wstring& b = L"");  // {} holes

}  // namespace lang

inline const std::wstring& T(const char* s) { return lang::tr(s); }
