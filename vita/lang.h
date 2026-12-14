// The languages of the menus. The texts in the code are German, lang.cpp has
// the English ones. No Vita or emulator headers here.
#pragma once
#include <string>

void set_english(bool on);
bool is_english();
const char *tr(const char *german);
std::string tr(const std::string &german);
