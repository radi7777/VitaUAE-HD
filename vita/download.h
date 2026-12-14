// Loads files over HTTPS.
#pragma once
#include <string>
// progress(done, size) is called often and stops the download with false.
// Error text or "".
std::string download(const std::string &url, const std::string &file, bool (*progress)(double done, double size));
