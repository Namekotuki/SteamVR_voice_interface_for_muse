#pragma once
#include <string>

namespace kleia {

// a17 branding: the application is "SteamVR Voice Interface for
// Muse". The connected Muse may have its own name (this user's is
// "Kleia"); when the web page exposes it (see the probe in
// browser_adapter.cpp) the UI shows that name, otherwise it falls
// back to plain "Muse". A configured display_name in the
// config file (steamvr-voice-interface-for-muse.cfg) always
// wins over detection.
//
// a18 renamed the user-visible files to the project name (exe,
// config, zip, manifest, profile folders) with legacy migration
// / forwarding; see include/kleia/naming.hpp. Identifiers that
// SteamVR keys user state by (app_key, action paths) and purely
// internal names (namespace, log tags) keep the historical
// "kleia" spelling on purpose.
inline const char* appName() {
    return "SteamVR Voice Interface for Muse";
}
inline const char* appShortName() { return "Muse Voice Interface"; }

// Cleans a candidate Muse name from config or the page: trims,
// collapses whitespace, drops control characters, and rejects
// values that cannot be a name (empty, over-long, URL-like, or
// generic UI text such as "Sign in"). Returns "" when rejected.
// UTF-8 is preserved (window titles can show it); the wrist panel
// additionally passes the result through asciiDisplayName().
std::string sanitizeMuseName(const std::string& raw);

// True for names that carry no identity beyond the product itself
// ("Muse", "Meta AI", ...). Detection treats these as "no name
// found" so the fallback wording is used instead.
bool isGenericMuseName(const std::string& name);

// Extracts a Muse name from a page title such as "Kleia | Muse"
// or "Chat with Kleia - Muse". Conservative on purpose: a chat
// title must not become the assistant's name. Returns "" when no
// confident pattern matches.
std::string museNameFromPageTitle(const std::string& title);

// Resolution order: explicit config (display_name, unless empty or
// "auto") > name detected on the Muse web page > "Muse".
std::string resolveMuseName(const std::string& configured,
                            const std::string& detected);

// Panel/dashboard rendering is an uppercase ASCII bitmap font, so
// names are reduced to the glyphs it has (A-Z 0-9 space - ' .).
// A name with no ASCII letters at all (e.g. only Japanese) yields
// "MUSE" there; the full name still appears in window titles.
std::string asciiDisplayName(const std::string& name);

}  // namespace kleia
