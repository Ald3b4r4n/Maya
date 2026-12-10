// Maya - UTF-8 strings <-> filesystem paths (Windows paths are UTF-16)
#pragma once
#include <filesystem>
#include <string>

namespace maya {

inline std::filesystem::path u8_to_path(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

inline std::string path_to_u8(const std::filesystem::path& p) {
    const std::u8string u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

// Ends with a separator
inline std::string as_dir(std::string s) {
    if (!s.empty() && s.back() != '/' && s.back() != '\\') s += '/';
    return s;
}

}  // namespace maya
