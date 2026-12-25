// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.1): backups of the save, made by hand from the game menu. Adapted from
// StevensND's nfsmw-nx (app/src/nfsmw/nfsmw_copias_partidas.cpp, GPL-3.0).
//
//   <NRO's folder>/save_backups/<YYYY-MM-DD_HH-MM-SS>/
//     save/               <user data>/<profile>/4E4D07FC/00000001 (MAINDATA.SAV, GHOST.SAV, REPLAY.SAV)
//     headers/            <user data>/<profile>/4E4D07FC/Headers/00000001
//     profile/            <user data>/4E4D07FC/profile (the title's profile settings), when there is one
//     achievements.toml   the achievements unlocked then
//   <NRO's folder>/save_backups/restore.txt        a restore asked for, done at the next start
//   <NRO's folder>/save_backups/restore.applying   the restore under way (an interrupted one is finished)
//
// Nothing is automatic: the player makes a backup, asks to restore one or deletes one. A restore happens when the game
// is opened again, before it reads anything: the state of that moment is kept first as "<date>_before_restore", and the
// backup's achievements are added to the unlocked ones (none is taken away).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rex {
class Runtime;
}  // namespace rex

namespace tekken6::saves {

// The game menu's languages, in game_menu_text.h's order.
constexpr int kLanguages = 12;

// The menu's texts. From kMsgFirst on: what an action answers.
enum Text : int {
  T_CREATE, H_CREATE, T_BACKUP, H_BACKUP, T_NONE, T_BEFORE_RESTORE, T_ACHIEVEMENTS, T_RESTORE, H_RESTORE,
  T_CANCEL, H_CANCEL, T_DELETE, H_DELETE, T_SURE, T_PRESS,
  M_CREATED, M_IN_USE, M_NOT_CREATED, M_NO_SAVE, M_REOPEN, M_UNREADABLE, M_NOT_PREPARED, M_FINISHING, M_CANCELLED,
  M_NOT_CANCELLED, M_DELETED, M_NOT_DELETED, M_PENDING,
  kTextCount
};
const char* TextOf(int language, int id);
// Every text of a language, for the menu's font.
std::string FontText(int language);

struct Backup {
  std::string name;  // its folder
  uint64_t bytes = 0;
  size_t achievements = 0;
};
// The backups there are, the newest first.
std::vector<Backup> List();
// "2026-12-22_21-40-05" as "2026-12-22 21:40", with "before restoring" after it for those a restore made.
std::string DateText(const std::string& name, int language);
// The backup a restore is waiting for; empty when there is none.
std::string PendingRestore();

// The menu's actions (the UI thread). Each answers one of the M_ texts.
Text Create(rex::Runtime* runtime);
Text RequestRestore(const std::string& name);
Text CancelRestore();
Text Delete(const std::string& name);

// At the start, after the runtime is set up and before the game's XEX is loaded (the achievements are read then): does
// the restore that was asked for and removes what a half-made backup left.
void ApplyPendingRestore(rex::Runtime* runtime);

}  // namespace tekken6::saves
