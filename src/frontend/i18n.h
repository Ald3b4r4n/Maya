// Maya - the menu's languages: English (the text in the code) and Brazilian Portuguese
#pragma once

namespace maya {

enum Language : int { LANG_AUTO, LANG_EN, LANG_PT, LANG_COUNT };

// LANG_AUTO follows the system's language.
void set_language(int lang);
bool portuguese();

// The text in the current language: `en` itself when there is no translation. A
// translation keeps the printf conversions of its English text, so format_arg lets the
// compiler check tr("...") as a format like the literal itself.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format_arg(1)))
#endif
const char* tr(const char* en);

}  // namespace maya
