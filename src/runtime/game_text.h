// Maya - the game's text in another language.
//
// The game's text is in text.db: one record a chunk ("TX00": count, size of the
// strings, then {id, offset, length} per string and the strings), in the game's own
// character codes. A translation file replaces strings by chunk and id; the records
// are rebuilt once, when the data files are opened, and handed to the game in place
// of the original ones (Game-DataFiles.c).
//
// Translation file (UTF-8), one string a line:
//     05000002 12<TAB>Maya: "Mãe? Mãe!"
// `|` ends a name and starts its description (items, skills), {xx} is a raw code in
// hex, # starts a comment line. Lines that do not parse are ignored.
#pragma once
#include <cstdint>
#include <string>

namespace gametext {

// The Brazilian Portuguese text built into Maya (lang/maya-ptbr.txt), as a path for load()
constexpr const char* kBuiltinPtbr = "builtin:pt-BR";

// Loads a translation: a file, or kBuiltinPtbr; "" or a missing file: the game's own
// text. Returns the number of strings read.
int load(const std::string& path);
bool has(uint32_t record_key);
// The translated record, from the original one ("" if the original is not a text chunk)
std::string apply(uint32_t record_key, const std::string& original);

// The game's character codes
std::string encode(const std::string& utf8);
std::string decode(const std::string& codes);  // UTF-8, unknown codes as {xx}

}  // namespace gametext
