// Character tests and case mapping for ASCII only, whatever the C runtime's locale.
//
// The original client's exe kept the C runtime in the "C" locale: only its Python (python24.dll, a C runtime of its own) took the
// user's locale from client.main.GameLoop's locale.setlocale(LC_ALL, ''). OpenRasa's Python shares the engine's runtime, so the
// <cctype> functions follow the user's code page there (measured, Windows' UCRT: Russian 1251 and English / German 1252 count 0xA0 as
// a space, 76 - 95 bytes above 127 as letters, 1252 '²' '³' '¹' as digits) - and they also take signed chars, undefined for bytes
// above 127. These give the "C" locale's answers for every byte: letters, digits and spaces are ASCII; bytes above 127 (and negative
// signed chars) are none of them and keep their case.
#pragma once

namespace tr {

inline bool asciiIsSpace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
inline bool asciiIsDigit(int c) { return c >= '0' && c <= '9'; }
inline bool asciiIsLower(int c) { return c >= 'a' && c <= 'z'; }
inline bool asciiIsUpper(int c) { return c >= 'A' && c <= 'Z'; }
inline bool asciiIsAlpha(int c) { return asciiIsLower(c) || asciiIsUpper(c); }
inline bool asciiIsAlnum(int c) { return asciiIsAlpha(c) || asciiIsDigit(c); }
inline int asciiToLower(int c) { return asciiIsUpper(c) ? c + ('a' - 'A') : c; }
inline int asciiToUpper(int c) { return asciiIsLower(c) ? c - ('a' - 'A') : c; }

}  // namespace tr
