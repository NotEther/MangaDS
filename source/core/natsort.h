#pragma once
#include <string>
// Case-insensitive ordering where digit runs compare by value: "Ch 5" < "Ch 10".
bool naturalLess(const std::string& a, const std::string& b);
// True for JPEG/PNG/WebP names that are real pages (not macOS metadata or hidden files).
bool isPageName(const std::string& name);
bool hasExtension(const std::string& name, const char* ext);
