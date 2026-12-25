// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.1): the save's backups (tekken6_save_backup.h). Adapted from StevensND's
// nfsmw-nx (app/src/nfsmw/nfsmw_copias_partidas.cpp, GPL-3.0).
//
// Safety:
//   - A backup is made with the content manager's save lock held and only while the game has no save open: meanwhile
//     the game cannot open, create or delete a save. It is written to <date>.tmp, each file is read back and compared,
//     and only then is the folder renamed to <date>.
//   - A restore never happens while the game runs. The menu writes restore.txt; the next start, before the game's XEX
//     is loaded, keeps the current state as <now>_before_restore, copies the backup beside each folder it replaces
//     (<folder>.restoring, checked), renames restore.txt to restore.applying and then swaps them. A start that finds
//     restore.applying only finishes the swaps that are left.
//   - Every file system call takes an error_code; on an error nothing of the player's is deleted.
#include "tekken6_save_backup.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <system_error>

#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/content_manager.h>
#include <rex/system/xam/user_profile.h>

namespace tekken6::saves {
namespace {

namespace fs = std::filesystem;

constexpr const char* kTitleId = "4E4D07FC";
constexpr const char* kSaveName = "TK65SaveData";
constexpr const char* kSavedGameType = "00000001";
constexpr const char* kRequestFile = "restore.txt";
constexpr const char* kApplyingFile = "restore.applying";
constexpr const char* kAchievementsFile = "achievements.toml";
constexpr const char* kTmp = ".tmp";
constexpr const char* kRestoring = ".restoring";
constexpr const char* kBeforeRestore = "_before_restore";

// Where the save lives: the content manager's root and the profile's folder.
struct Places {
  fs::path root;
  std::string xuid;
};

struct Part {
  const char* name;  // in a backup
  fs::path live;     // the game's
};

std::vector<Part> Parts(const Places& p) {
  const fs::path title = p.root / p.xuid / kTitleId;
  return {{"save", title / kSavedGameType},
          {"headers", title / "Headers" / kSavedGameType},
          {"profile", p.root / kTitleId / "profile"}};
}

fs::path BackupsFolder() {
  fs::path exe = rex::filesystem::GetExecutableFolder();
#if defined(__SWITCH__)
  const std::string text = exe.string();
  if (text.rfind("sdmc:/", 0) == 0) exe = text.substr(5);  // as ReXApp does with the data roots
#endif
  return exe / "save_backups";
}

std::optional<Places> PlacesOf(rex::Runtime* runtime) {
  auto* kernel = runtime ? runtime->kernel_state() : nullptr;
  if (!kernel || !kernel->content_manager() || !kernel->user_profile()) return std::nullopt;
  Places p;
  p.root = kernel->content_manager()->root_path();
  if (p.root.empty()) return std::nullopt;
  char xuid[24];
  std::snprintf(xuid, sizeof(xuid), "%016llX", static_cast<unsigned long long>(kernel->user_profile()->xuid()));
  p.xuid = xuid;
  return p;
}

fs::path With(const fs::path& path, const char* suffix) {
  fs::path p = path;
  p += suffix;
  return p;
}

bool EndsWith(const std::string& s, const char* suffix) {
  const size_t n = std::strlen(suffix);
  return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
}

// A folder name that comes from a record on the SD card: it cannot leave the backups folder.
bool SafeName(const std::string& s) {
  return !s.empty() && s != "." && s != ".." && s.find_first_of("/\\:") == std::string::npos;
}

bool Exists(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p, ec) && !ec;
}

bool IsDirectory(const fs::path& p) {
  std::error_code ec;
  return fs::is_directory(p, ec) && !ec;
}

// Lists a folder. false on any error, the last step's too (the list would be partial).
bool ListFolder(const fs::path& folder, std::vector<fs::directory_entry>& out) {
  out.clear();
  std::error_code ec;
  fs::directory_iterator it(folder, ec);
  if (ec) return false;
  for (; it != fs::directory_iterator(); it.increment(ec)) {
    if (ec) return false;
    out.push_back(*it);
  }
  return !ec;
}

// std::filesystem::remove_all fails on the Switch (it deletes while it walks): the folder is listed whole first. true
// when nothing is left.
bool RemoveTree(const fs::path& path) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return !ec;
  if (IsDirectory(path)) {
    std::vector<fs::directory_entry> entries;
    if (!ListFolder(path, entries)) return false;
    for (const auto& e : entries)
      if (!RemoveTree(e.path())) return false;
  }
  fs::remove(path, ec);
  return !ec;
}

bool SameBytes(const fs::path& a, const fs::path& b) {
  std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
  if (!fa || !fb) return false;
  std::vector<char> ba(64 * 1024), bb(64 * 1024);
  for (;;) {
    fa.read(ba.data(), std::streamsize(ba.size()));
    fb.read(bb.data(), std::streamsize(bb.size()));
    if (fa.bad() || fb.bad() || fa.gcount() != fb.gcount()) return false;
    if (std::memcmp(ba.data(), bb.data(), size_t(fa.gcount())) != 0) return false;
    if (fa.eof() || fb.eof()) return fa.eof() && fb.eof();
  }
}

// Copies a file in chunks and reads both again to compare.
bool CopyChecked(const fs::path& from, const fs::path& to) {
  {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!in || !out) return false;
    std::vector<char> buffer(64 * 1024);
    while (in) {
      in.read(buffer.data(), std::streamsize(buffer.size()));
      if (in.bad()) return false;
      out.write(buffer.data(), in.gcount());
      if (!out) return false;
    }
    out.close();
    if (out.fail()) return false;
  }
  return SameBytes(from, to);
}

bool CopyTree(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::create_directories(to, ec);
  if (!IsDirectory(to)) return false;
  std::vector<fs::directory_entry> entries;
  if (!ListFolder(from, entries)) return false;
  for (const auto& e : entries) {
    const fs::path target = to / e.path().filename();
    if (IsDirectory(e.path())) {
      if (!CopyTree(e.path(), target)) return false;
    } else if (!CopyChecked(e.path(), target)) {
      REXLOG_WARN("[save-backup] cannot copy {}", rex::path_to_utf8(e.path()));
      return false;
    }
  }
  return true;
}

uint64_t BytesOf(const fs::path& folder) {
  uint64_t total = 0;
  std::vector<fs::directory_entry> entries;
  if (!ListFolder(folder, entries)) return 0;
  for (const auto& e : entries) {
    if (IsDirectory(e.path())) {
      total += BytesOf(e.path());
    } else {
      std::error_code ec;
      const auto size = fs::file_size(e.path(), ec);
      if (!ec) total += size;
    }
  }
  return total;
}

// The save in a "00000001" folder (the game's or a backup's "save") is there and not empty.
bool HasSave(const fs::path& saved_games) {
  std::error_code ec;
  const auto size = fs::file_size(saved_games / kSaveName / "MAINDATA.SAV", ec);
  return !ec && size > 0;
}

std::optional<std::string> ReadText(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream text;
  text << f.rdbuf();
  if (f.bad()) return std::nullopt;
  return text.str();
}

bool WriteText(const fs::path& path, const std::string& text) {
  {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(text.data(), std::streamsize(text.size()));
    f.close();
    if (f.fail()) return false;
  }
  const auto back = ReadText(path);
  return back && *back == text;
}

// A restore record: one line, the backup's folder. nullopt: it is there and cannot be read; empty: there is none.
std::optional<std::string> ReadRecord(const fs::path& path) {
  std::error_code ec;
  const bool there = fs::exists(path, ec);
  if (ec) return std::nullopt;
  if (!there) return std::string();
  auto text = ReadText(path);
  if (!text || text->size() < 2 || text->back() != '\n') return std::nullopt;
  text->pop_back();
  if (!SafeName(*text)) return std::nullopt;
  return text;
}

// ---- Achievements (<user data>/achievements/4E4D07FC.toml, the SDK's achievement_manager.cpp) ------------------------
using Unlocks = std::map<uint32_t, uint64_t>;  // identifier -> date (FILETIME)

// Empty when there is no file; nullopt when it cannot be read or understood.
std::optional<Unlocks> ReadUnlocks(const fs::path& path) {
  std::error_code ec;
  const bool there = fs::exists(path, ec);
  if (ec) return std::nullopt;
  Unlocks unlocks;
  if (!there) return unlocks;
  const auto text = ReadText(path);
  if (!text) return std::nullopt;
  std::istringstream lines(*text);
  std::string line;
  uint32_t id = 0;
  bool in_entry = false;
  while (std::getline(lines, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    unsigned long long date = 0;
    unsigned number = 0;
    int read = 0;
    if (std::sscanf(line.c_str(), "[unlocked.%u]%n", &number, &read) == 1 && size_t(read) == line.size()) {
      id = number;
      in_entry = true;
      unlocks.emplace(id, 0);
    } else if (in_entry && std::sscanf(line.c_str(), "filetime = %llu%n", &date, &read) == 1 &&
               size_t(read) == line.size()) {
      unlocks[id] = date;
    } else {
      return std::nullopt;
    }
  }
  return unlocks;
}

std::string UnlocksText(const Unlocks& unlocks) {
  std::string text = "# Achievement unlock state - managed by ReXGlue runtime\n\n";
  for (const auto& [id, date] : unlocks)
    text += "[unlocked." + std::to_string(id) + "]\nfiletime = " + std::to_string(date) + "\n\n";
  return text;
}

void Add(Unlocks& to, const Unlocks& from) {
  for (const auto& [id, date] : from) {
    const auto [it, added] = to.emplace(id, date);
    if (!added && date != 0 && (it->second == 0 || date < it->second)) it->second = date;
  }
}

// The backup's achievements added to the unlocked ones. false: to be tried again at the next start.
bool RestoreUnlocks(const fs::path& backup, const fs::path& live) {
  const auto saved = ReadUnlocks(backup / kAchievementsFile);
  if (!saved) {
    REXLOG_WARN("[save-backup] the backup's achievements cannot be read: the current ones stay as they are");
    return true;
  }
  if (saved->empty()) return true;
  const auto current = ReadUnlocks(live);
  if (!current) {
    REXLOG_WARN("[save-backup] the current achievements cannot be read: not touched");
    return true;
  }
  Unlocks all = *current;
  // A cut between removing the file and renaming the new one (here or in the SDK) leaves them in the .tmp.
  const fs::path temporary = With(live, kTmp);
  if (const auto half = ReadUnlocks(temporary)) Add(all, *half);
  Add(all, *saved);
  if (all == *current) return true;
  std::error_code ec;
  fs::create_directories(live.parent_path(), ec);
  if (!WriteText(temporary, UnlocksText(all))) return false;
  ec.clear();
  fs::remove(live, ec);  // on the SD card rename does not replace a file
  ec.clear();
  fs::rename(temporary, live, ec);
  if (ec) return false;
  REXLOG_INFO("[save-backup] achievements: {} before, {} in the backup, {} now", current->size(), saved->size(),
              all.size());
  return true;
}

// ---- Backups -------------------------------------------------------------------------------------------------------

std::string Now() {
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &now);
#else
  localtime_r(&now, &tm);
#endif
  char text[32];
  std::strftime(text, sizeof(text), "%Y-%m-%d_%H-%M-%S", &tm);
  return text;
}

// A backup of the game's state now. Returns its name; nullopt when it could not be made (nothing is left of it).
std::optional<std::string> MakeBackup(const Places& places, const char* suffix, const Unlocks& unlocks) {
  const fs::path base = BackupsFolder();
  const std::string stem = Now();
  std::string name = stem + suffix;
  for (int n = 2; Exists(base / name) || Exists(base / (name + kTmp)); ++n) {
    if (n > 100) return std::nullopt;
    name = stem + "_" + std::to_string(n) + suffix;
  }
  const fs::path temporary = base / (name + kTmp);
  std::error_code ec;
  fs::create_directories(temporary, ec);
  bool ok = IsDirectory(temporary);
  for (const Part& part : Parts(places)) {
    if (ok && IsDirectory(part.live)) ok = CopyTree(part.live, temporary / part.name);
  }
  if (ok && !unlocks.empty()) ok = WriteText(temporary / kAchievementsFile, UnlocksText(unlocks));
  if (ok) {
    ec.clear();
    fs::rename(temporary, base / name, ec);
    ok = !ec;
  }
  if (!ok) {
    RemoveTree(temporary);
    return std::nullopt;
  }
  return name;
}

// The SDK sets a save aside (<title>/Rewriting) while the game writes it again; one left there by an earlier run is an
// unfinished write, and the SDK would put it back over a restored save. It is put back now.
void PutBackUnfinished(const Places& places) {
  const fs::path title = places.root / places.xuid / kTitleId;
  const fs::path aside = title / "Rewriting" / kSavedGameType / kSaveName;
  if (!IsDirectory(aside)) return;
  const fs::path live = title / kSavedGameType / kSaveName;
  if (!RemoveTree(live)) return;
  std::error_code ec;
  fs::create_directories(live.parent_path(), ec);
  ec.clear();
  fs::rename(aside, live, ec);
  REXLOG_WARN("[save-backup] the save's last write never finished: the one before it {}",
              ec ? "could not be put back" : "is back");
}

// restore.applying: the swaps that are left. true when the restore is done.
bool FinishRestore(const Places& places, const std::string& name) {
  bool done = true;
  for (const Part& part : Parts(places)) {
    const fs::path staged = With(part.live, kRestoring);
    if (!Exists(staged)) continue;  // already in its place, or the backup has no such part
    std::error_code ec;
    if (!RemoveTree(part.live)) {
      done = false;
      continue;
    }
    fs::rename(staged, part.live, ec);
    if (ec) done = false;
  }
  if (!done) return false;
  return RestoreUnlocks(BackupsFolder() / name,
                        places.root / "achievements" / (std::string(kTitleId) + ".toml"));
}

// restore.txt: the current state kept and the backup copied beside the game's folders. true: ready to swap.
bool PrepareRestore(const Places& places, const std::string& name) {
  const fs::path backup = BackupsFolder() / name;
  if (!HasSave(backup / "save")) {
    REXLOG_WARN("[save-backup] restore of {}: the backup has no save that can be read; nothing changed", name);
    return false;
  }
  PutBackUnfinished(places);
  const auto parts = Parts(places);
  if (IsDirectory(parts[0].live)) {
    const auto unlocks = ReadUnlocks(places.root / "achievements" / (std::string(kTitleId) + ".toml"));
    const auto before = MakeBackup(places, kBeforeRestore, unlocks ? *unlocks : Unlocks());
    if (!before) {
      REXLOG_WARN("[save-backup] restore of {}: the current save could not be kept; tried again at the next start", name);
      return false;
    }
    REXLOG_INFO("[save-backup] the current save is kept as {}", *before);
  }
  for (const Part& part : parts) {
    const fs::path staged = With(part.live, kRestoring);
    if (!RemoveTree(staged)) return false;
    if (IsDirectory(backup / part.name) && !CopyTree(backup / part.name, staged)) {
      RemoveTree(staged);
      REXLOG_WARN("[save-backup] restore of {}: could not copy it; tried again at the next start", name);
      return false;
    }
  }
  return true;
}

// en fr de it es pl ru pt ja ko zh-Hans zh-Hant (game_menu_text.h), in Text's order.
const char* const kTexts[kTextCount][kLanguages] = {
    // T_CREATE
    {"Back Up Now", "Sauvegarder maintenant", "Jetzt sichern", "Crea copia ora", "Crear copia ahora",
     "Utwórz kopię", "Создать копию", "Fazer cópia agora", "今すぐバックアップ",
     "지금 백업", "立即备份", "立即備份"},
    // H_CREATE
    {"Keeps a copy of your save and your achievements. Your save doesn't change.",
     "Garde une copie de votre sauvegarde et de vos succès. Votre sauvegarde ne change pas.",
     "Legt eine Kopie deines Spielstands und deiner Erfolge an. Dein Spielstand bleibt gleich.",
     "Conserva una copia del salvataggio e degli obiettivi. Il salvataggio non cambia.",
     "Guarda una copia de tu partida y de tus logros. No cambia tu partida.",
     "Zachowuje kopię zapisu i osiągnięć. Twój zapis się nie zmienia.",
     "Сохраняет копию сохранения и достижений. Само сохранение не меняется.",
     "Guarda uma cópia do seu save e das suas conquistas. O save não muda.",
     "セーブと実績をコピーします。セーブ自体は変わりません。",
     "저장 데이터와 도전 과제를 복사해 둡니다. 저장 데이터는 바뀌지 않습니다.",
     "保留存档和成就的副本。存档本身不会改变。",
     "保留存檔和成就的副本。存檔本身不會改變。"},
    // T_BACKUP
    {"Backup", "Copie", "Sicherung", "Copia", "Copia", "Kopia", "Копия", "Cópia", "バックアップ",
     "백업", "备份", "備份"},
    // H_BACKUP
    {"Choose a backup with left and right.", "Choisissez une copie avec gauche et droite.",
     "Wähle mit links und rechts eine Sicherung.", "Scegli una copia con sinistra e destra.",
     "Elige una copia con izquierda y derecha.", "Wybierz kopię w lewo lub w prawo.",
     "Выберите копию кнопками влево и вправо.",
     "Escolha uma cópia com esquerda e direita.", "左右でバックアップを選びます。",
     "왼쪽과 오른쪽으로 백업을 고르세요.", "用左右键选择备份。",
     "用左右鍵選擇備份。"},
    // T_NONE
    {"None", "Aucune", "Keine", "Nessuna", "Ninguna", "Brak", "Нет", "Nenhuma", "なし", "없음", "无",
     "無"},
    // T_BEFORE_RESTORE
    {"before restoring", "avant restauration", "vor Wiederherstellung", "prima del ripristino",
     "antes de restaurar", "przed przywróceniem", "до восстановления", "antes de restaurar",
     "復元前", "복원 전", "还原前", "還原前"},
    // T_ACHIEVEMENTS
    {"Achievements in this backup:", "Succès dans cette copie :", "Erfolge in dieser Sicherung:",
     "Obiettivi in questa copia:", "Logros en esta copia:", "Osiągnięcia w tej kopii:",
     "Достижения в этой копии:", "Conquistas nesta cópia:",
     "このバックアップの実績：", "이 백업의 도전 과제:", "此备份中的成就：",
     "此備份中的成就："},
    // T_RESTORE
    {"Restore This Backup", "Restaurer cette copie", "Diese Sicherung laden", "Ripristina questa copia",
     "Restaurar esta copia", "Przywróć tę kopię", "Восстановить копию",
     "Restaurar esta cópia", "このバックアップを復元", "이 백업 복원", "还原此备份",
     "還原此備份"},
    // H_RESTORE
    {"Done when the game is opened again. The current save is kept as another backup. You don't lose any achievements.",
     "Appliqué au prochain lancement du jeu. La sauvegarde actuelle est gardée comme une autre copie. Vous ne perdez aucun succès.",
     "Geschieht beim nächsten Start des Spiels. Der aktuelle Spielstand bleibt als weitere Sicherung. Du verlierst keine Erfolge.",
     "Si applica alla prossima apertura del gioco. Il salvataggio attuale resta come altra copia. Non perdi nessun obiettivo.",
     "Se aplica al volver a abrir el juego. La partida actual se guarda como otra copia. No pierdes ningún logro.",
     "Nastąpi po ponownym uruchomieniu gry. Obecny zapis zostanie zachowany jako kolejna kopia. Nie stracisz żadnych osiągnięć.",
     "Выполняется при следующем запуске игры. Текущее сохранение останется как ещё одна копия. Достижения не теряются.",
     "Aplica-se ao abrir o jogo de novo. O save atual é guardado como outra cópia. Você não perde nenhuma conquista.",
     "次にゲームを起動したときに行われます。今のセーブは別のバックアップとして残ります。実績は失われません。",
     "게임을 다시 열 때 적용됩니다. 현재 저장 데이터는 다른 백업으로 남습니다. 도전 과제는 사라지지 않습니다.",
     "下次打开游戏时生效。当前存档会另存为一个备份。不会丢失任何成就。",
     "下次開啟遊戲時生效。目前的存檔會另存為一個備份。不會遺失任何成就。"},
    // T_CANCEL
    {"Cancel Restore", "Annuler la restauration", "Wiederherstellung abbrechen", "Annulla ripristino",
     "Cancelar restauración", "Anuluj przywracanie", "Отменить восстановление",
     "Cancelar restauração", "復元を取り消す", "복원 취소", "取消还原", "取消還原"},
    // H_CANCEL
    {"A restore is waiting for the next start of the game. Press to cancel it.",
     "Une restauration attend le prochain lancement du jeu. Appuyez pour l'annuler.",
     "Eine Wiederherstellung wartet auf den nächsten Start des Spiels. Drücken bricht sie ab.",
     "Un ripristino attende la prossima apertura del gioco. Premi per annullarlo.",
     "Hay una restauración pendiente para cuando vuelvas a abrir el juego. Pulsa para cancelarla.",
     "Przywracanie czeka na następne uruchomienie gry. Naciśnij, aby je anulować.",
     "Восстановление ждёт следующего запуска игры. Нажмите, чтобы отменить.",
     "Há uma restauração à espera da próxima abertura do jogo. Pressione para cancelar.",
     "次の起動時に復元する予定です。押すと取り消します。",
     "다음 게임 실행 때 복원할 예정입니다. 누르면 취소합니다.",
     "已安排在下次打开游戏时还原。按下可取消。",
     "已安排在下次開啟遊戲時還原。按下可取消。"},
    // T_DELETE
    {"Delete This Backup", "Supprimer cette copie", "Diese Sicherung löschen", "Elimina questa copia",
     "Borrar esta copia", "Usuń tę kopię", "Удалить копию", "Apagar esta cópia",
     "このバックアップを削除", "이 백업 삭제", "删除此备份", "刪除此備份"},
    // H_DELETE
    {"Deletes only the chosen backup. Your save doesn't change.",
     "Supprime seulement la copie choisie. Votre sauvegarde ne change pas.",
     "Löscht nur die gewählte Sicherung. Dein Spielstand bleibt gleich.",
     "Elimina solo la copia scelta. Il salvataggio non cambia.",
     "Borra solo la copia elegida. Tu partida no cambia.",
     "Usuwa tylko wybraną kopię. Twój zapis się nie zmienia.",
     "Удаляет только выбранную копию. Сохранение не меняется.",
     "Apaga só a cópia escolhida. O seu save não muda.",
     "選んだバックアップだけを削除します。セーブは変わりません。",
     "선택한 백업만 삭제합니다. 저장 데이터는 바뀌지 않습니다.",
     "只删除所选备份。存档不会改变。", "只刪除所選備份。存檔不會改變。"},
    // T_SURE
    {"Sure? Press again", "Sûr ? Appuyez encore", "Sicher? Erneut drücken", "Sicuro? Premi ancora",
     "¿Seguro? Pulsa otra vez", "Na pewno? Naciśnij znów", "Точно? Нажмите ещё раз",
     "Certeza? Pressione de novo", "よろしいですか？もう一度", "확실합니까? 다시 누르세요",
     "确定？再按一次", "確定？再按一次"},
    // T_PRESS
    {"Press", "Appuyer", "Drücken", "Premi", "Pulsar", "Naciśnij", "Нажать", "Pressionar", "押す",
     "누르기", "按下", "按下"},
    // M_CREATED
    {"Backup created.", "Copie créée.", "Sicherung erstellt.", "Copia creata.", "Copia creada.",
     "Kopia utworzona.", "Копия создана.", "Cópia criada.",
     "バックアップを作成しました。", "백업을 만들었습니다.", "备份已创建。",
     "備份已建立。"},
    // M_IN_USE
    {"The game is using the save right now. Try again in a moment.",
     "Le jeu utilise la sauvegarde en ce moment. Réessayez dans un instant.",
     "Das Spiel benutzt den Spielstand gerade. Versuche es gleich noch einmal.",
     "Il gioco sta usando il salvataggio. Riprova tra un momento.",
     "El juego está usando la partida ahora mismo. Inténtalo de nuevo en un momento.",
     "Gra używa teraz zapisu. Spróbuj ponownie za chwilę.",
     "Игра сейчас использует сохранение. Повторите чуть позже.",
     "O jogo está usando o save agora. Tente de novo daqui a pouco.",
     "ゲームがセーブを使用中です。少し待ってからやり直してください。",
     "게임이 저장 데이터를 사용 중입니다. 잠시 후 다시 시도하세요.",
     "游戏正在使用存档。请稍后再试。", "遊戲正在使用存檔。請稍後再試。"},
    // M_NOT_CREATED
    {"The backup could not be made. Your save has not changed.",
     "La copie n'a pas pu être faite. Votre sauvegarde n'a pas changé.",
     "Die Sicherung ist fehlgeschlagen. Dein Spielstand ist unverändert.",
     "Non è stato possibile creare la copia. Il salvataggio non è cambiato.",
     "No se ha podido crear la copia. Tu partida no ha cambiado.",
     "Nie udało się utworzyć kopii. Twój zapis się nie zmienił.",
     "Не удалось создать копию. Сохранение не изменилось.",
     "Não foi possível criar a cópia. O seu save não mudou.",
     "バックアップを作成できませんでした。セーブは変わっていません。",
     "백업을 만들지 못했습니다. 저장 데이터는 바뀌지 않았습니다.",
     "无法创建备份。存档没有改变。", "無法建立備份。存檔沒有改變。"},
    // M_NO_SAVE
    {"There is no save yet. Play until the game saves, then try again.",
     "Aucune sauvegarde pour le moment. Jouez jusqu'à ce que le jeu sauvegarde, puis réessayez.",
     "Noch kein Spielstand. Spiele, bis das Spiel speichert, und versuche es dann erneut.",
     "Non c'è ancora un salvataggio. Gioca finché il gioco non salva, poi riprova.",
     "Aún no hay partida. Juega hasta que el juego guarde y vuelve a intentarlo.",
     "Nie ma jeszcze zapisu. Graj, aż gra zapisze, i spróbuj ponownie.",
     "Сохранения пока нет. Играйте, пока игра не сохранится, и повторите.",
     "Ainda não há save. Jogue até o jogo salvar e tente de novo.",
     "セーブがまだありません。ゲームがセーブするまで遊んでから、やり直してください。",
     "아직 저장 데이터가 없습니다. 게임이 저장할 때까지 플레이한 뒤 다시 시도하세요.",
     "尚无存档。请先游戏直到自动存档，然后再试。",
     "尚無存檔。請先遊玩直到遊戲存檔，然後再試。"},
    // M_REOPEN
    {"Close the game and open it again to restore this backup.",
     "Fermez le jeu et relancez-le pour restaurer cette copie.",
     "Beende das Spiel und starte es neu, um diese Sicherung zu laden.",
     "Chiudi e riapri il gioco per ripristinare questa copia.",
     "Cierra y vuelve a abrir el juego para restaurar esta copia.",
     "Zamknij grę i uruchom ją ponownie, aby przywrócić tę kopię.",
     "Закройте игру и откройте её снова, чтобы восстановить копию.",
     "Feche e abra o jogo de novo para restaurar esta cópia.",
     "ゲームを終了して起動し直すと、このバックアップが復元されます。",
     "게임을 닫고 다시 열면 이 백업이 복원됩니다.",
     "关闭并重新打开游戏即可还原此备份。", "關閉並重新開啟遊戲即可還原此備份。"},
    // M_UNREADABLE
    {"This backup can't be read. Nothing has changed.", "Cette copie est illisible. Rien n'a changé.",
     "Diese Sicherung ist nicht lesbar. Nichts wurde geändert.",
     "Questa copia non è leggibile. Non è cambiato nulla.", "Esta copia no se puede leer. No ha cambiado nada.",
     "Nie można odczytać tej kopii. Nic się nie zmieniło.",
     "Эта копия не читается. Ничего не изменилось.",
     "Não é possível ler esta cópia. Nada mudou.",
     "このバックアップを読み取れません。何も変わっていません。",
     "이 백업을 읽을 수 없습니다. 바뀐 것은 없습니다.",
     "无法读取此备份。没有任何改变。", "無法讀取此備份。沒有任何改變。"},
    // M_NOT_PREPARED
    {"The restore could not be prepared. Nothing has changed.",
     "La restauration n'a pas pu être préparée. Rien n'a changé.",
     "Die Wiederherstellung konnte nicht vorbereitet werden. Nichts wurde geändert.",
     "Non è stato possibile preparare il ripristino. Non è cambiato nulla.",
     "No se ha podido preparar la restauración. No ha cambiado nada.",
     "Nie udało się przygotować przywracania. Nic się nie zmieniło.",
     "Не удалось подготовить восстановление. Ничего не изменилось.",
     "Não foi possível preparar a restauração. Nada mudou.",
     "復元を準備できませんでした。何も変わっていません。",
     "복원을 준비하지 못했습니다. 바뀐 것은 없습니다.",
     "无法准备还原。没有任何改变。", "無法準備還原。沒有任何改變。"},
    // M_FINISHING
    {"A restore is being finished. Close the game and open it again first.",
     "Une restauration se termine. Fermez d'abord le jeu et relancez-le.",
     "Eine Wiederherstellung wird abgeschlossen. Starte das Spiel zuerst neu.",
     "Un ripristino è in corso. Prima chiudi e riapri il gioco.",
     "Se está terminando una restauración. Primero cierra y vuelve a abrir el juego.",
     "Trwa przywracanie. Najpierw zamknij grę i uruchom ją ponownie.",
     "Идёт восстановление. Сначала закройте игру и откройте её снова.",
     "Uma restauração está terminando. Primeiro feche e abra o jogo de novo.",
     "復元を完了しています。先にゲームを起動し直してください。",
     "복원을 마치는 중입니다. 먼저 게임을 닫고 다시 여세요.",
     "正在完成还原。请先关闭并重新打开游戏。",
     "正在完成還原。請先關閉並重新開啟遊戲。"},
    // M_CANCELLED
    {"Restore cancelled.", "Restauration annulée.", "Wiederherstellung abgebrochen.", "Ripristino annullato.",
     "Restauración cancelada.", "Przywracanie anulowane.", "Восстановление отменено.",
     "Restauração cancelada.", "復元を取り消しました。", "복원을 취소했습니다.",
     "已取消还原。", "已取消還原。"},
    // M_NOT_CANCELLED
    {"The restore could not be cancelled.", "La restauration n'a pas pu être annulée.",
     "Die Wiederherstellung konnte nicht abgebrochen werden.", "Non è stato possibile annullare il ripristino.",
     "No se ha podido cancelar la restauración.", "Nie udało się anulować przywracania.",
     "Не удалось отменить восстановление.",
     "Não foi possível cancelar a restauração.", "復元を取り消せませんでした。",
     "복원을 취소하지 못했습니다.", "无法取消还原。", "無法取消還原。"},
    // M_DELETED
    {"Backup deleted.", "Copie supprimée.", "Sicherung gelöscht.", "Copia eliminata.", "Copia borrada.",
     "Kopia usunięta.", "Копия удалена.", "Cópia apagada.",
     "バックアップを削除しました。", "백업을 삭제했습니다.", "备份已删除。",
     "備份已刪除。"},
    // M_NOT_DELETED
    {"The backup could not be deleted.", "La copie n'a pas pu être supprimée.",
     "Die Sicherung konnte nicht gelöscht werden.", "Non è stato possibile eliminare la copia.",
     "No se ha podido borrar la copia.", "Nie udało się usunąć kopii.",
     "Не удалось удалить копию.", "Não foi possível apagar a cópia.",
     "バックアップを削除できませんでした。", "백업을 삭제하지 못했습니다.",
     "无法删除备份。", "無法刪除備份。"},
    // M_PENDING
    {"A restore is pending. Cancel it before deleting backups.",
     "Une restauration est en attente. Annulez-la avant de supprimer des copies.",
     "Eine Wiederherstellung steht aus. Brich sie ab, bevor du Sicherungen löschst.",
     "C'è un ripristino in attesa. Annullalo prima di eliminare copie.",
     "Hay una restauración pendiente. Cancélala antes de borrar copias.",
     "Przywracanie oczekuje. Anuluj je przed usunięciem kopii.",
     "Ожидается восстановление. Отмените его, прежде чем удалять копии.",
     "Há uma restauração pendente. Cancele-a antes de apagar cópias.",
     "復元待ちです。削除する前に取り消してください。",
     "복원이 대기 중입니다. 백업을 삭제하기 전에 취소하세요.",
     "有待处理的还原。删除备份前请先取消。",
     "有待處理的還原。刪除備份前請先取消。"},
};

}  // namespace

const char* TextOf(int language, int id) {
  if (id < 0 || id >= kTextCount) return "";
  return kTexts[id][language >= 0 && language < kLanguages ? language : 0];
}

std::string FontText(int language) {
  std::string all;
  for (int i = 0; i < kTextCount; ++i) all += TextOf(language, i);
  return all;
}

std::vector<Backup> List() {
  std::vector<Backup> backups;
  std::vector<fs::directory_entry> entries;
  if (!ListFolder(BackupsFolder(), entries)) return backups;
  for (const auto& e : entries) {
    const std::string name = rex::path_to_utf8(e.path().filename());
    if (!IsDirectory(e.path()) || EndsWith(name, kTmp)) continue;
    const auto unlocks = ReadUnlocks(e.path() / kAchievementsFile);
    backups.push_back({name, BytesOf(e.path()), unlocks ? unlocks->size() : 0});
  }
  std::sort(backups.begin(), backups.end(), [](const Backup& a, const Backup& b) { return a.name > b.name; });
  return backups;
}

std::string DateText(const std::string& name, int language) {
  int y = 0, mo = 0, d = 0, h = 0, mi = 0;
  if (std::sscanf(name.c_str(), "%4d-%2d-%2d_%2d-%2d", &y, &mo, &d, &h, &mi) != 5) return name;
  char text[64];
  std::snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
  std::string date = text;
  if (EndsWith(name, kBeforeRestore)) date += std::string(" (") + TextOf(language, T_BEFORE_RESTORE) + ")";
  return date;
}

std::string PendingRestore() {
  const auto record = ReadRecord(BackupsFolder() / kRequestFile);
  // One that cannot be read counts as pending: it can be cancelled.
  return record ? *record : std::string("?");
}

Text Create(rex::Runtime* runtime) {
  const auto places = PlacesOf(runtime);
  if (!places) return M_NOT_CREATED;
  auto* kernel = runtime->kernel_state();
  auto* content = kernel->content_manager();
  // With the lock held the game cannot open, create or delete a save; with one already open, no backup.
  const auto lock = content->TryLockSaves();
  if (!lock.owns_lock() || content->SavedGameBusy()) return M_IN_USE;
  if (!HasSave(Parts(*places)[0].live)) return M_NO_SAVE;
  // The achievements from memory: their file may be being written.
  Unlocks unlocks;
  const auto& manager = kernel->achievements();
  for (const auto& a : manager.ListAchievements())
    if (manager.IsUnlocked(a.id)) unlocks.emplace(a.id, manager.GetUnlockTime(a.id));
  const auto name = MakeBackup(*places, "", unlocks);
  if (!name) {
    REXLOG_WARN("[save-backup] the backup could not be made");
    return M_NOT_CREATED;
  }
  REXLOG_INFO("[save-backup] {} made ({} achievements)", *name, unlocks.size());
  return M_CREATED;
}

Text RequestRestore(const std::string& name) {
  const fs::path base = BackupsFolder();
  if (Exists(base / kApplyingFile)) return M_FINISHING;
  if (!SafeName(name) || !HasSave(base / name / "save")) return M_UNREADABLE;
  const fs::path temporary = base / (std::string(kRequestFile) + kTmp);
  if (!WriteText(temporary, name + "\n")) return M_NOT_PREPARED;
  std::error_code ec;
  fs::remove(base / kRequestFile, ec);
  ec.clear();
  fs::rename(temporary, base / kRequestFile, ec);
  if (ec) return M_NOT_PREPARED;
  REXLOG_INFO("[save-backup] restore of {} asked for: done at the next start", name);
  return M_REOPEN;
}

Text CancelRestore() {
  std::error_code ec;
  fs::remove(BackupsFolder() / kRequestFile, ec);
  return ec ? M_NOT_CANCELLED : M_CANCELLED;
}

Text Delete(const std::string& name) {
  const fs::path base = BackupsFolder();
  // With a record that cannot be read, which backup is pending is not known: none is deleted.
  for (const char* file : {kRequestFile, kApplyingFile}) {
    const auto record = ReadRecord(base / file);
    if (!record || *record == name) return M_PENDING;
  }
  if (!SafeName(name) || !RemoveTree(base / name)) return M_NOT_DELETED;
  REXLOG_INFO("[save-backup] {} deleted", name);
  return M_DELETED;
}

void ApplyPendingRestore(rex::Runtime* runtime) {
  const auto places = PlacesOf(runtime);
  if (!places) return;
  const fs::path base = BackupsFolder();
  std::vector<fs::directory_entry> entries;
  if (!ListFolder(base, entries)) return;  // no backups folder: nothing was ever asked
  for (const auto& e : entries)
    if (IsDirectory(e.path()) && EndsWith(rex::path_to_utf8(e.path().filename()), kTmp)) RemoveTree(e.path());

  auto applying = ReadRecord(base / kApplyingFile);
  if (!applying) {
    REXLOG_ERROR("[save-backup] {} cannot be read: everything is left as it is", kApplyingFile);
    return;
  }
  if (applying->empty()) {
    const auto request = ReadRecord(base / kRequestFile);
    if (!request) {
      REXLOG_ERROR("[save-backup] {} cannot be read: nothing restored", kRequestFile);
      return;
    }
    if (request->empty()) {
      for (const Part& part : Parts(*places)) RemoveTree(With(part.live, kRestoring));  // of a cancelled restore
      return;
    }
    if (!PrepareRestore(*places, *request)) return;
    std::error_code ec;
    fs::rename(base / kRequestFile, base / kApplyingFile, ec);
    if (ec) return;
    applying = *request;
  }
  if (!FinishRestore(*places, *applying)) {
    REXLOG_ERROR("[save-backup] restore of {} not finished; tried again at the next start", *applying);
    return;
  }
  std::error_code ec;
  fs::remove(base / kApplyingFile, ec);
  REXLOG_INFO("[save-backup] {} restored", *applying);
}

}  // namespace tekken6::saves
