// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0): the updater's window: the notice in a corner while in the menus and the
// card (offer, download, end), with the game menu's font and colours (tekken6_update.h). Adapted from nfsmw-nx's
// nfsmw_actualizacion.cpp and nfsmw_cuadro.h (StevensND, GPL-3.0).
#include "tekken6_update.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <mutex>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>

#include "game_menu.h"

namespace tekken6::update {
namespace {

// ---- Texts: en fr de it es pl ru pt ja ko zh-Hans zh-Hant (game_menu_text.h) ----
enum {
  T_AVAILABLE, T_YOU_HAVE, T_PRESS, T_NEWS, T_DOWNLOAD, T_SKIP,
  T_NOT_NOW, T_UPDATE, T_DOWNLOADING, T_CANCEL, T_READY, T_RESTART,
  T_KEEP, T_QUIT, T_FAILED, T_FAILED_HELP, T_RETRY, T_BACK,
  T_WEB, T_ROW, T_ROW_HELP,
  T_COUNT
};
const char* const kTexts[T_COUNT][kLanguages] = {
    {"A new version is available: %s", "Une nouvelle version est disponible : %s", "Eine neue Version ist verfügbar: %s",
     "È disponibile una nuova versione: %s", "Hay una nueva versión disponible: %s", "Dostępna jest nowa wersja: %s",
     "Доступна новая версия: %s", "Há uma nova versão disponível: %s", "新しいバージョンがあります: %s",
     "새 버전이 있습니다: %s", "有新版本可用：%s", "有新版本可用：%s"},
    {"You have version %s.", "Vous avez la version %s.", "Du hast Version %s.", "Hai la versione %s.",
     "Tienes la versión %s.", "Masz wersję %s.", "У вас версия %s.", "Você tem a versão %s.",
     "現在のバージョンは %s です。", "현재 버전은 %s입니다.", "您当前的版本是 %s。", "您目前的版本是 %s。"},
    {"Open the game menu (%s) to update", "Ouvrez le menu du jeu (%s) pour mettre à jour", "Öffne das Spielmenü (%s) zum Aktualisieren", "Apri il menu di gioco (%s) per aggiornare", "Abre el menú del juego (%s) para actualizar", "Otwórz menu gry (%s), aby zaktualizować", "Откройте меню игры (%s), чтобы обновить", "Abra o menu do jogo (%s) para atualizar", "ゲームメニュー（%s）を開いて更新", "게임 메뉴(%s)를 열어 업데이트", "打开游戏菜单（%s）即可更新", "開啟遊戲選單（%s）即可更新"},
    {"What's new", "Nouveautés", "Neuerungen", "Novità", "Novedades", "Co nowego", "Что нового", "Novidades", "新機能",
     "새로운 기능", "新内容", "新內容"},
    {"Download: %d MB. Your saves and settings are kept.", "Téléchargement : %d Mo. Vos sauvegardes et réglages sont conservés.", "Download: %d MB. Deine Spielstände und Einstellungen bleiben erhalten.", "Download: %d MB. Salvataggi e impostazioni vengono mantenuti.", "Descarga: %d MB. Tus partidas y ajustes se conservan.", "Pobieranie: %d MB. Zapisy i ustawienia zostaną zachowane.", "Загрузка: %d МБ. Сохранения и настройки останутся.", "Download: %d MB. Seus saves e ajustes são mantidos.", "ダウンロード: %d MB。セーブデータと設定はそのまま残ります。", "다운로드: %d MB. 저장 데이터와 설정은 그대로 유지됩니다.", "下载：%d MB。您的存档和设置都会保留。", "下載：%d MB。您的存檔和設定都會保留。"},
    {"Don't notify me about this version", "Ne plus signaler cette version", "Für diese Version nicht mehr melden",
     "Non avvisare per questa versione", "No avisar de esta versión", "Nie powiadamiaj o tej wersji",
     "Не сообщать об этой версии", "Não avisar sobre esta versão", "このバージョンは通知しない",
     "이 버전은 알리지 않기", "不再提示此版本", "不再提示此版本"},
    {"Not now", "Pas maintenant", "Nicht jetzt", "Non ora", "Ahora no", "Nie teraz", "Не сейчас", "Agora não",
     "今はしない", "나중에", "以后再说", "以後再說"},
    {"Update", "Mettre à jour", "Aktualisieren", "Aggiorna", "Actualizar", "Aktualizuj", "Обновить", "Atualizar", "更新",
     "업데이트", "更新", "更新"},
    {"Downloading version %s", "Téléchargement de la version %s", "Version %s wird heruntergeladen",
     "Download della versione %s", "Descargando la versión %s", "Pobieranie wersji %s", "Загрузка версии %s",
     "Baixando a versão %s", "バージョン %s をダウンロード中", "버전 %s 다운로드 중", "正在下载版本 %s",
     "正在下載版本 %s"},
    {"Cancel", "Annuler", "Abbrechen", "Annulla", "Cancelar", "Anuluj", "Отмена", "Cancelar", "キャンセル", "취소",
     "取消", "取消"},
    {"Version %s is ready", "La version %s est prête", "Version %s ist bereit", "La versione %s è pronta",
     "La versión %s está lista", "Wersja %s jest gotowa", "Версия %s готова", "A versão %s está pronta",
     "バージョン %s の準備ができました", "버전 %s 준비 완료", "版本 %s 已就绪", "版本 %s 已就緒"},
    {"Close the game and open it again to finish updating.", "Fermez le jeu et rouvrez-le pour terminer la mise à jour.",
     "Schließe das Spiel und öffne es erneut, um die Aktualisierung abzuschließen.",
     "Chiudi il gioco e riaprilo per completare l'aggiornamento.",
     "Cierra y vuelve a abrir el juego para terminar de actualizar.",
     "Zamknij grę i otwórz ją ponownie, aby dokończyć aktualizację.",
     "Закройте игру и откройте её снова, чтобы завершить обновление.",
     "Feche o jogo e abra-o novamente para concluir a atualização.",
     "ゲームを終了してもう一度起動すると、更新が完了します。", "게임을 종료하고 다시 실행하면 업데이트가 완료됩니다.",
     "关闭并重新打开游戏即可完成更新。", "關閉並重新開啟遊戲即可完成更新。"},
    {"Keep playing", "Continuer à jouer", "Weiterspielen", "Continua a giocare", "Seguir jugando", "Graj dalej",
     "Продолжить игру", "Continuar jogando", "ゲームを続ける", "계속 플레이", "继续游戏", "繼續遊戲"},
    {"Close the game", "Fermer le jeu", "Spiel schließen", "Chiudi il gioco", "Cerrar el juego", "Zamknij grę",
     "Закрыть игру", "Fechar o jogo", "ゲームを終了", "게임 종료", "关闭游戏", "關閉遊戲"},
    {"The update could not be completed", "La mise à jour n'a pas pu être effectuée",
     "Die Aktualisierung ist fehlgeschlagen", "Impossibile completare l'aggiornamento", "No se ha podido actualizar",
     "Nie udało się zaktualizować", "Не удалось обновить", "Não foi possível atualizar", "更新できませんでした",
     "업데이트하지 못했습니다", "更新失败", "更新失敗"},
    {"Your version has not been changed. Check the connection and the free space on the SD card.",
     "Votre version n'a pas été modifiée. Vérifiez la connexion et l'espace libre de la carte SD.",
     "Deine Version wurde nicht verändert. Prüfe die Verbindung und den freien Speicher der SD-Karte.",
     "La tua versione non è stata modificata. Controlla la connessione e lo spazio libero sulla scheda SD.",
     "Tu versión sigue igual que antes. Comprueba la conexión y el espacio libre de la tarjeta SD.",
     "Twoja wersja nie została zmieniona. Sprawdź połączenie i wolne miejsce na karcie SD.",
     "Ваша версия не изменилась. Проверьте соединение и свободное место на карте SD.",
     "Sua versão não foi alterada. Verifique a conexão e o espaço livre do cartão SD.",
     "現在のバージョンは変更されていません。接続と SD カードの空き容量を確認してください。",
     "현재 버전은 그대로입니다. 연결 상태와 SD 카드의 남은 공간을 확인하세요.",
     "您的版本没有改变。请检查网络连接和 SD 卡的剩余空间。", "您的版本沒有改變。請檢查網路連線和 SD 卡的剩餘空間。"},
    {"Try again", "Réessayer", "Erneut versuchen", "Riprova", "Reintentar", "Spróbuj ponownie", "Повторить",
     "Tentar novamente", "再試行", "다시 시도", "重试", "重試"},
    {"Back", "Retour", "Zurück", "Indietro", "Volver", "Wróć", "Назад", "Voltar", "戻る", "뒤로", "返回", "返回"},
    {"This version needs new shader files. Update it with the web installer: %s",
     "Cette version nécessite de nouveaux fichiers de shaders. Mettez-la à jour avec l'installateur web : %s",
     "Diese Version braucht neue Shader-Dateien. Aktualisiere sie mit dem Web-Installer: %s",
     "Questa versione richiede nuovi file degli shader. Aggiornala con l'installer web: %s",
     "Esta versión necesita archivos de shaders nuevos. Actualízala con el instalador web: %s",
     "Ta wersja wymaga nowych plików shaderów. Zaktualizuj ją instalatorem internetowym: %s",
     "Этой версии нужны новые файлы шейдеров. Обновите её через веб-установщик: %s",
     "Esta versão precisa de novos arquivos de shaders. Atualize-a com o instalador web: %s",
     "このバージョンには新しいシェーダーファイルが必要です。Web インストーラーで更新してください: %s",
     "이 버전에는 새 셰이더 파일이 필요합니다. 웹 설치 프로그램으로 업데이트하세요: %s",
     "此版本需要新的着色器文件。请使用网页安装程序更新：%s", "此版本需要新的著色器檔案。請使用網頁安裝程式更新：%s"},
    {"Update available: %s", "Mise à jour disponible : %s", "Update verfügbar: %s", "Aggiornamento disponibile: %s", "Actualización disponible: %s", "Dostępna aktualizacja: %s", "Доступно обновление: %s", "Atualização disponível: %s", "アップデートがあります: %s", "업데이트 가능: %s", "有可用更新：%s", "有可用更新：%s"},
    {"A new version of this port. This menu closes and shows what is new; nothing is downloaded until you choose Update.", "Une nouvelle version de ce portage. Ce menu se ferme et affiche les nouveautés ; rien n'est téléchargé tant que vous ne choisissez pas Mettre à jour.", "Eine neue Version dieses Ports. Dieses Menü schließt sich und zeigt die Neuerungen; heruntergeladen wird erst, wenn du Aktualisieren wählst.", "Una nuova versione di questo porting. Il menu si chiude e mostra le novità; non si scarica nulla finché non scegli Aggiorna.", "Una versión nueva de este port. Se cierra este menú y se muestran las novedades; no se descarga nada hasta que elijas Actualizar.", "Nowa wersja tego portu. To menu zamknie się i pokaże nowości; nic nie zostanie pobrane, dopóki nie wybierzesz Aktualizuj.", "Новая версия этого порта. Меню закроется и покажет, что нового; ничего не загружается, пока вы не выберете «Обновить».", "Uma nova versão deste port. Este menu fecha-se e mostra as novidades; nada é descarregado até escolher Atualizar.", "この移植版の新しいバージョンです。このメニューを閉じて新機能を表示します。「更新」を選ぶまで何もダウンロードしません。", "이 이식판의 새 버전입니다. 이 메뉴를 닫고 새 기능을 보여 줍니다. 업데이트를 선택하기 전에는 아무것도 다운로드하지 않습니다.", "此移植版的新版本。将关闭此菜单并显示新内容；选择「更新」之前不会下载任何内容。", "此移植版的新版本。將關閉此選單並顯示新內容；選擇「更新」之前不會下載任何內容。"},
};
int Row(int language) { return std::clamp(language, 0, kLanguages - 1); }

template <typename V>
std::string With(const char* format, V value) {
  char b[640];
  std::snprintf(b, sizeof(b), format, value);
  return b;
}

std::atomic<bool> g_open_requested{false};  // the game menu's row

// The game menu's buttons, as the notice names them.
std::string MenuButtons() {
  const std::string combo = rex::cvar::GetFlagByName("input_menu_combo");
  if (combo == "LSTICK+RSTICK") return "L3 + R3";
  if (combo == "L+R+MINUS") return "L + R + (-)";
  if (combo == "L+R+PLUS") return "L + R + (+)";
  if (combo == "ZL+ZR+MINUS") return "ZL + ZR + (-)";
  return combo.empty() ? "F8" : combo;
}

void Skip(const std::filesystem::path& config, const std::string& version) {  // kept in the toml too
  rex::cvar::SetFlagByName("tekken_update_skip", version);
  const bool good = blur::GameMenuWriteKey(config, "tekken_update_skip", "\"" + version + "\"");
  REXLOG_INFO("[update] no notice for {}{}", version, good ? "" : " (the toml cannot be written)");
}

class Dialog final : public rex::ui::ImGuiDialog {
 public:
  Dialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config, std::function<int()> language,
         std::function<void()> quit)
      : ImGuiDialog(drawer), config_(std::move(config)), language_(std::move(language)), quit_(std::move(quit)) {}
  ~Dialog() override {
    if (open_) rex::ui::SetGameInputBlocked(false);
  }

  bool WantsFrame() const override {
    return open_ || g_open_requested.load(std::memory_order_relaxed) || NoticeVisible();
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    if (blur::g_renut_game_menu_open.load(std::memory_order_relaxed)) return;  // the game menu is on top
    // Asked from the game menu: opens once the menu has handed the controllers back (every button up).
    if (!open_ && g_open_requested.load(std::memory_order_acquire) && !rex::ui::GameInputBlocked()) {
      g_open_requested.store(false, std::memory_order_relaxed);
      if (CurrentPhase() != Phase::kNone) {
        open_ = true;
        closing_ = released_ = false;
        rex::ui::SetGameInputBlocked(true);
        REXLOG_INFO("[update] card open");
      }
    }
    if (!open_) {
      if (NoticeVisible()) Notice(io);
      return;
    }
    rex::ui::NoteGameInputBlockDrawn();
    if (closing_) {  // the game gets the controllers back when no button is held
      if (!AnyButton()) {
        rex::ui::SetGameInputBlocked(false);
        open_ = closing_ = false;
      }
      return;
    }
    rex::ui::SetGameInputBlocked(true);  // the game menu may have been opened and closed over the card
    if (!released_ && !AnyButton()) released_ = true;
    Card(io);
  }

 private:
  static constexpr float kNoticeSeconds = 20.0f;

  struct Button {
    const char* letter;
    ImGuiKey key, pc_key;
    const char* text;
    bool main;
  };

  static bool AnyButton() {
    for (ImGuiKey k :
         {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadFaceLeft,
          ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
          ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2, ImGuiKey_GamepadStart,
          ImGuiKey_GamepadBack, ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_Enter, ImGuiKey_Escape})
      if (ImGui::IsKeyDown(k)) return true;
    return false;
  }

  bool NoticeVisible() const {
    if (notice_time_ >= kNoticeSeconds || open_ || CurrentPhase() != Phase::kAvailable || !InMenus() ||
        rex::ui::GameInputBlocked())
      return false;
    return !NoticeSkipped();
  }

  const char* T(int i) const { return kTexts[i][row_]; }

  // A window with the menu's font and colours. width: as a share of the screen (0: that of its texts).
  bool Begin(ImGuiIO& io, const char* id, ImVec2 position, ImVec2 pivot, float width) {
    row_ = Row(language_ ? language_() : 0);
    look_ = blur::GameMenuLook(io);
    ImGui::PushFont(look_.font, look_.font_size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, look_.back);
    ImGui::PushStyleColor(ImGuiCol_Border, look_.accent);
    ImGui::PushStyleColor(ImGuiCol_Text, look_.text);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(look_.font_size, look_.font_size * 0.7f));
    ImGui::SetNextWindowPos(position, ImGuiCond_Always, pivot);
    if (width > 0) ImGui::SetNextWindowSize(ImVec2(std::floor(io.DisplaySize.x * width), 0.0f), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
    if (width <= 0) flags |= ImGuiWindowFlags_AlwaysAutoResize;
    return ImGui::Begin(id, nullptr, flags);
  }
  void End() {
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
  }
  void Title(const std::string& t) {
    ImGui::PushStyleColor(ImGuiCol_Text, look_.accent);
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
  }
  void Small(const std::string& t, bool dim) {
    ImGui::PushFont(look_.small_font, look_.small_size);
    ImGui::PushStyleColor(ImGuiCol_Text, dim ? look_.dim : look_.text);
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }
  void Gap(float lines) { ImGui::Dummy(ImVec2(0, look_.font_size * lines)); }

  // The buttons, on the right; one a line when they do not fit on one. Returns the one pressed (controller or finger)
  // or -1.
  int Buttons(const std::vector<Button>& buttons) {
    Gap(0.3f);
    ImFont* f = look_.small_font;
    const float px = look_.small_size, pad = px * 0.6f, height = px * 1.8f, gap = px * 0.6f;
    std::vector<std::string> t;
    std::vector<float> w;
    float total = -gap;
    for (const Button& b : buttons) {
      t.push_back(std::string(b.letter) + ": " + b.text);
      w.push_back(f->CalcTextSizeA(px, FLT_MAX, 0.0f, t.back().c_str()).x + 2 * pad);
      total += w.back() + gap;
    }
    const float width = ImGui::GetContentRegionAvail().x;
    const bool one_line = total <= width;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    int pressed = -1;
    float x = o.x + width - total, y = o.y;
    for (size_t i = 0; i < buttons.size(); ++i) {
      const ImVec2 a(one_line ? x : o.x + width - w[i], y), b(a.x + w[i], a.y + height);
      const ImU32 border = ImGui::GetColorU32(look_.accent);
      if (buttons[i].main) d->AddRectFilled(a, b, border, 4.0f);
      d->AddRect(a, b, border, 4.0f);
      d->AddText(f, px, ImVec2(a.x + pad, a.y + (height - px) * 0.5f),
                 ImGui::GetColorU32(buttons[i].main ? ImVec4(0.02f, 0.05f, 0.03f, 1.0f) : look_.text), t[i].c_str());
      if (one_line)
        x += w[i] + gap;
      else
        y += height + gap * 0.6f;
      if (released_ && (ImGui::IsKeyPressed(buttons[i].key, false) || ImGui::IsKeyPressed(buttons[i].pc_key, false) ||
                        (ImGui::IsMouseClicked(0) && ImGui::IsMouseHoveringRect(a, b, false))))
        pressed = int(i);
    }
    ImGui::Dummy(ImVec2(width, one_line ? height : y - o.y));
    return pressed;
  }

  void Notice(ImGuiIO& io) {
    if (notice_time_ == 0.0f) REXLOG_INFO("[update] notice on screen");
    notice_time_ += std::clamp(io.DeltaTime, 0.001f, 0.1f);  // 20 s on screen in all
    const Release release = CurrentRelease();
    const float m = io.DisplaySize.y * 0.04f;
    if (Begin(io, "##tekken_update_notice", ImVec2(io.DisplaySize.x - m, m), ImVec2(1, 0), 0)) {
      ImGui::PushStyleColor(ImGuiCol_Text, look_.accent);
      ImGui::TextUnformatted(With(T(T_AVAILABLE), release.version.c_str()).c_str());
      ImGui::PopStyleColor();
      ImGui::TextUnformatted(With(T(T_YOU_HAVE), BuildVersion()).c_str());
      Gap(0.2f);
      ImGui::TextUnformatted(With(T(T_PRESS), MenuButtons().c_str()).c_str());
    }
    End();
  }

  // The news in the menu's language, or in English when there are none or the font lacks a character (the Japanese,
  // Korean and Chinese glyphs are only the ones the menu's texts use).
  const std::vector<std::string>& News(const Release& p) const {
    const auto& n = p.news[row_];
    if (row_ == 0 || n.empty()) return p.news[0];
    ImFontBaked* baked = ImGui::GetFontBaked();
    for (const std::string& l : n) {
      for (const char* s = l.c_str(); *s;) {
        const unsigned char c = static_cast<unsigned char>(*s);
        const int k = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        unsigned u = k == 1 ? c : c & (0xFFu >> (k + 1));
        for (int i = 1; i < k; ++i) {
          if (!s[i]) return p.news[0];
          u = (u << 6) | (static_cast<unsigned char>(s[i]) & 0x3Fu);
        }
        if (u > 0xFFFF || !baked->FindGlyphNoFallback(ImWchar(u))) return p.news[0];
        s += k;
      }
    }
    return n;
  }

  void Card(ImGuiIO& io) {
    const Phase phase = CurrentPhase();
    if (phase != seen_) {
      seen_ = phase;
      released_ = false;  // one screen's button does not count for the next
      release_ = CurrentRelease();
    }
    const Release& p = release_;
    // Accept and back follow the layout, as in the game menu (game_menu.cpp).
    const bool by_letter = io.ConfigNavSwapGamepadButtons;
    const ImGuiKey yes = by_letter ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
    const ImGuiKey no = by_letter ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
    const char* const yes_letter = by_letter ? "A" : "B";
    const char* const no_letter = by_letter ? "B" : "A";
    bool leave = false;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 110));
    if (Begin(io, "##tekken_update_card", ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImVec2(0.5f, 0.5f),
              0.64f)) {
      if (phase == Phase::kAvailable) {
        Title(With(T(T_AVAILABLE), p.version.c_str()));
        Small(With(T(T_YOU_HAVE), BuildVersion()), true);
        const auto& n = News(p);
        if (!n.empty()) {
          Gap(0.2f);
          ImGui::TextUnformatted(T(T_NEWS));
          for (const std::string& l : n) Small("- " + l, false);
        }
        Gap(0.2f);
        if (p.shaders != kShaders) {  // new shader files: only the web installer can make them
          ImGui::TextWrapped("%s", With(T(T_WEB), kWebInstaller).c_str());
          switch (Buttons({{"X", ImGuiKey_GamepadFaceUp, ImGuiKey_X, T(T_SKIP), false},
                           {no_letter, no, ImGuiKey_Escape, T(T_BACK), true}})) {
            case 0:
              Skip(config_, p.version);
              leave = true;
              break;
            case 1:
              leave = true;
              break;
          }
        } else {
          Small(With(T(T_DOWNLOAD), int((p.nro_bytes + (1 << 20) - 1) >> 20)), true);
          switch (Buttons({{"X", ImGuiKey_GamepadFaceUp, ImGuiKey_X, T(T_SKIP), false},
                           {no_letter, no, ImGuiKey_Escape, T(T_NOT_NOW), false},
                           {yes_letter, yes, ImGuiKey_Enter, T(T_UPDATE), true}})) {
            case 0:
              Skip(config_, p.version);
              leave = true;
              break;
            case 1:
              leave = true;
              break;
            case 2:
              Download();
              break;
          }
        }
      } else if (phase == Phase::kDownloading) {
        Title(With(T(T_DOWNLOADING), p.version.c_str()));
        const uint64_t done = std::min(DownloadedBytes(), p.nro_bytes);
        const float part = p.nro_bytes ? float(double(done) / double(p.nro_bytes)) : 0.0f;
        Gap(0.3f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, look_.accent);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, look_.accent_dark);
        ImGui::ProgressBar(part, ImVec2(-1.0f, look_.font_size * 0.5f), "");
        ImGui::PopStyleColor(2);
        char t[64];
        std::snprintf(t, sizeof(t), "%d / %d MB (%d %%)", int(done >> 20), int((p.nro_bytes + (1 << 20) - 1) >> 20),
                      int(part * 100.0f));
        Small(t, false);
        if (Buttons({{no_letter, no, ImGuiKey_Escape, T(T_CANCEL), false}}) == 0) Cancel();
      } else if (phase == Phase::kReady) {
        Title(With(T(T_READY), p.version.c_str()));
        ImGui::TextWrapped("%s", T(T_RESTART));
        switch (Buttons({{no_letter, no, ImGuiKey_Escape, T(T_KEEP), false},
                         {yes_letter, yes, ImGuiKey_Enter, T(T_QUIT), true}})) {
          case 0:
            leave = true;
            break;
          case 1:
            REXLOG_INFO("[update] closing the game");
            leave = true;
            if (quit_) quit_();
            break;
        }
      } else {
        Title(T(T_FAILED));
        ImGui::TextWrapped("%s", T(T_FAILED_HELP));
        switch (Buttons({{no_letter, no, ImGuiKey_Escape, T(T_BACK), false},
                         {yes_letter, yes, ImGuiKey_Enter, T(T_RETRY), true}})) {
          case 0:
            leave = true;
            break;
          case 1:
            Download();
            break;
        }
      }
    }
    End();
    if (leave) {
      closing_ = true;
      notice_time_ = kNoticeSeconds;  // seen
    }
  }

  std::filesystem::path config_;
  std::function<int()> language_;
  std::function<void()> quit_;
  blur::GameMenuStyle look_{};
  Release release_;
  Phase seen_ = Phase::kNone;
  int row_ = 0;
  bool open_ = false, closing_ = false, released_ = false;
  float notice_time_ = 0.0f;
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> MakeDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config,
                                                   std::function<int()> language, std::function<void()> quit) {
  return std::make_unique<Dialog>(drawer, std::move(config), std::move(language), std::move(quit));
}

std::string MenuLabel(int language) {
  return With(kTexts[T_ROW][Row(language)], CurrentRelease().version.c_str());
}

std::string MenuHelp(int language) { return kTexts[T_ROW_HELP][Row(language)]; }

void RequestCard() { g_open_requested.store(true, std::memory_order_release); }

std::string FontText(int language) {
  std::string s;
  for (const auto& t : kTexts) s += t[Row(language)];
  return s;
}

}  // namespace tekken6::update
