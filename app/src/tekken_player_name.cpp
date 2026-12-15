// tekken6-nx (2026-12-14): the player's own name (gamertag) instead of the fixed "User".
// Tekken 6 asks the Xbox 360 for the profile's gamertag (XamUserGetName / XamUserGetGamerTag); the SDK answers with the
// player_name cvar (sdk/src/system/xam/user_profile.cpp), "User" when it is empty. Called from OnPreSetup, when the
// toml is loaded and the profile is not made yet:
//   1. player_name in the toml, as it is (it wins);
//   2. else player_name.txt next to the NRO (a UTF-8 BOM is ignored);
//   3. else, on the Switch only, the system keyboard once, filled with the nickname of the account that opened the
//      game; what it gives (or the nickname, or "User", when cancelled) goes to player_name.txt so it is asked once.
// The profile's settings folder does not follow the name (UserProfile::storage_name), so saves and options stay.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/string.h>

#if defined(__SWITCH__)
#include <switch.h>
#endif

REXCVAR_DECLARE(std::string, player_name);  // sdk/src/system/xam/user_profile.cpp

#if defined(__SWITCH__)
namespace rex::kernel::xam {
// sdk/src/kernel/xam/xam_ui_switch.cpp
enum class SwitchKeyboardResult { kAccepted, kCancelled, kUnavailable };
SwitchKeyboardResult ShowSwitchKeyboard(const std::u16string& title, const std::u16string& description,
                                        const std::u16string& default_text, uint32_t flags, uint32_t max_chars,
                                        std::u16string& out_text);
}  // namespace rex::kernel::xam
#endif

namespace tekken {

namespace {

constexpr size_t kMaxUnits = 15;  // an Xbox 360 gamertag: 15 characters

// Spaces and tabs off both ends, then at most 15 UTF-16 units (a surrogate pair is not split).
std::string CleanName(const std::string& in) {
    std::u16string s = rex::string::to_utf16(in);
    auto blank = [](char16_t c) { return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n'; };
    size_t a = 0, b = s.size();
    while (a < b && blank(s[a])) ++a;
    while (b > a && blank(s[b - 1])) --b;
    s = s.substr(a, b - a);
    if (s.size() > kMaxUnits) {
        size_t n = kMaxUnits;
        if (s[n - 1] >= 0xD800 && s[n - 1] <= 0xDBFF) --n;  // a high surrogate without its pair
        s.resize(n);
        while (!s.empty() && blank(s.back())) s.pop_back();
    }
    return rex::string::to_utf8(s);
}

std::filesystem::path NameFile() { return rex::filesystem::GetExecutableFolder() / "player_name.txt"; }

bool ReadNameFile(std::string& out) {
    FILE* f = std::fopen(NameFile().string().c_str(), "rb");
    if (!f) return false;
    char buf[256];
    const size_t n = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    std::string s(buf, n);
    if (s.size() >= 3 && uint8_t(s[0]) == 0xEF && uint8_t(s[1]) == 0xBB && uint8_t(s[2]) == 0xBF) s.erase(0, 3);
    const size_t eol = s.find_first_of("\r\n");
    if (eol != std::string::npos) s.resize(eol);
    out = s;
    return true;
}

void WriteNameFile(const std::string& name) {
    FILE* f = std::fopen(NameFile().string().c_str(), "wb");
    if (!f) {
        REXLOG_WARN("[player_name] could not write {}", NameFile().string());
        return;
    }
    std::fwrite(name.data(), 1, name.size(), f);
    std::fputc('\n', f);
    std::fclose(f);
}

#if defined(__SWITCH__)
// The nickname of the account that opened the game ("" when there is none).
std::string AccountNickname() {
    std::string nickname;
    if (R_FAILED(accountInitialize(AccountServiceType_Application))) return nickname;
    AccountUid uid{};
    Result rc = accountGetPreselectedUser(&uid);
    if (R_FAILED(rc) || !accountUidIsValid(&uid)) rc = accountGetLastOpenedUser(&uid);
    if (R_FAILED(rc) || !accountUidIsValid(&uid)) {
        // Started from a forwarder no user is preselected and the last opened user can be empty (V2 console test):
        // the console's first user, only to fill the keyboard.
        AccountUid uids[ACC_USER_LIST_SIZE] = {};
        s32 total = 0;
        rc = accountListAllUsers(uids, ACC_USER_LIST_SIZE, &total);
        if (R_SUCCEEDED(rc) && total > 0) uid = uids[0];
    }
    if (R_SUCCEEDED(rc) && accountUidIsValid(&uid)) {
        AccountProfile profile;
        if (R_SUCCEEDED(accountGetProfile(&profile, uid))) {
            AccountProfileBase base{};
            if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) {
                nickname.assign(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
            }
            accountProfileClose(&profile);
        }
    }
    accountExit();
    return nickname;
}
#endif

}  // namespace

void ApplyPlayerName() {
    // 1. The toml.
    const std::string from_toml = CleanName(REXCVAR_GET(player_name));
    if (!from_toml.empty()) {
        REXCVAR_SET(player_name, from_toml);
        REXLOG_INFO("[player_name] '{}' from the toml", from_toml);
        return;
    }
    // 2. player_name.txt.
    std::string from_file;
    if (ReadNameFile(from_file)) {
        from_file = CleanName(from_file);
        if (from_file.empty()) from_file = "User";
        REXCVAR_SET(player_name, from_file);
        REXLOG_INFO("[player_name] '{}' from {}", from_file, NameFile().string());
        return;
    }
#if defined(__SWITCH__)
    // 3. First start: the keyboard, filled with the account's nickname.
    const std::string nickname = CleanName(AccountNickname());
    std::u16string typed;
    const auto result = rex::kernel::xam::ShowSwitchKeyboard(
        u"Nombre de jugador", u"Así te verán en las partidas (máx. 15)", rex::string::to_utf16(nickname), 0,
        uint32_t(kMaxUnits), typed);
    std::string name;
    const char* how = "cancelled";
    if (result == rex::kernel::xam::SwitchKeyboardResult::kAccepted) {
        name = CleanName(rex::string::to_utf8(typed));
        how = "accepted";
    } else if (result == rex::kernel::xam::SwitchKeyboardResult::kUnavailable) {
        how = "no keyboard";
    }
    if (name.empty()) name = nickname.empty() ? std::string("User") : nickname;
    WriteNameFile(name);  // even when cancelled: asked once
    REXCVAR_SET(player_name, name);
    REXLOG_INFO("[player_name] '{}' at the first start (keyboard: {}; account nickname '{}'), saved to {}", name, how,
                nickname, NameFile().string());
#else
    // The PC has no system keyboard: the toml or "User".
    REXCVAR_SET(player_name, std::string("User"));
    REXLOG_INFO("[player_name] 'User' (no name in the toml, no player_name.txt)");
#endif
}

}  // namespace tekken
