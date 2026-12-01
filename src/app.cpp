#include "app.h"
#include "shell.h"
#include "code_auth.h"
#include <shellapi.h>
#include <thread>
#include <set>

std::wstring Item::Status() const {
    if (deleting) return Tr(L"Deleting…", L"Удаляется…", L"Suppression…");
    if (launching) return Tr(L"Starting…", L"Запускается…", L"Démarrage…");
    if (closing) return Tr(L"Closing…", L"Закрывается…", L"Fermeture…");
    if (p.pid) return Tr(L"Open", L"Открыт", L"Ouvrir");
    return Util::When(p.lastUsed);
}

namespace App {
    std::vector<Item> items;
    HWND tray = nullptr;
    HICON smallIcon = nullptr;

    enum : UINT { WM_TRAY = WM_APP + 1, WM_REFRESHED, WM_LAUNCHED, WM_ADDED, WM_SIGNAL, WM_RENAME, WM_CODE_AUTH, WM_RUN, WM_DELETED };
    enum : UINT_PTR { TimerRefresh = 1, TimerSoon = 2, TimerHide = 3, TimerCode = 4, TimerUpdate = 5 };
    const int HotkeyPicker = 1, HotkeyAccount = 10;   // 11..19 for Ctrl+Alt+1..9

    static UINT taskbarCreated;
    static bool refreshing = false, refreshAgain = false, iconAdded = false, hotkeyFailed = false;
    static std::vector<int> accountTaken;
    static std::wstring pendingRename;
    static HANDLE showEvt, exitEvt, addEvt;
    static bool codeBusy = false;
    static std::wstring codeProfile, codeProblem;
    static void RedrawAll();

    std::wstring CodeProfile() { return codeProfile; }
    std::wstring CodeProblem() { return codeProblem; }
    bool CodeBusy() { return codeBusy; }
    struct CodeResult { std::wstring profile, error; bool requested = false; };

    static void UpdateCode(const std::wstring& id, bool requested) {
        if (codeBusy) return;
        Profile profile;
        if (requested && !id.empty()) {
            auto it = Find(id); if (!it) return;
            profile = it->p;
        }
        codeBusy = true;
        std::thread([profile, requested] {
            auto r = new CodeResult(); r->requested = requested;
            try {
                if (!requested) CodeAuth::Sync();
                else if (profile.id.empty()) CodeAuth::Restore();
                else CodeAuth::Use(profile);
            } catch (const std::wstring& error) { r->error = error; }
              catch (...) { r->error = Tr(L"Couldn't change the Claude Code account", L"Не удалось сменить аккаунт Claude Code", L"Impossible de changer le compte Claude Code"); }
            try { r->profile = CodeAuth::Selected(); } catch (...) {}
            if (!PostMessageW(tray, WM_CODE_AUTH, 0, (LPARAM)r)) delete r;
        }).detach();
        RedrawAll();
    }

    void UseForCode(const std::wstring& id) { UpdateCode(id, true); }

    Item* Find(const std::wstring& id) { for (auto& i : items) if (_wcsicmp(i.p.id.c_str(), id.c_str()) == 0) return &i; return nullptr; }

    static void RedrawAll() { Picker::Invalidate(); Flyout::Invalidate(); SettingsWin::Invalidate(); }

    // ------------------------------------------------------------ settings

    bool Autostart() { return Core::AutostartEnabled(); }
    void SetAutostart(bool on) { Core::SetAutostart(on); }
    bool AskAtStartup() { return Settings::Flag(L"AskAtStartup", true); }
    void SetAskAtStartup(bool on) { Settings::Set(L"AskAtStartup", on); }
    // The picker's own switch: shown at sign-in means started with Windows and asking.
    bool ShowAtStartup() { return Autostart() && AskAtStartup(); }
    void SetShowAtStartup(bool on) { if (on && !Autostart()) SetAutostart(true); SetAskAtStartup(on); }
    int Countdown() { return Settings::Int(L"CountdownSeconds", 5); }
    void SetCountdown(int s) { Settings::Set(L"CountdownSeconds", s); }
    bool HideAfterLaunch() { return Settings::Flag(L"HideAfterLaunch", true); }
    void SetHideAfterLaunch(bool on) { Settings::Set(L"HideAfterLaunch", on); }
    bool KeepInTray() { return Settings::Flag(L"KeepInTray", true); }
    void SetKeepInTray(bool on) { Settings::Set(L"KeepInTray", on); }
    bool SplitTaskbar() { return Settings::Flag(L"SplitTaskbar", false); }

    static std::vector<Profile> Profiles() { std::vector<Profile> v; for (auto& i : items) v.push_back(i.p); return v; }

    void SetSplitTaskbar(bool on) { Settings::Set(L"SplitTaskbar", on); WinShell::SplitUpdate(Profiles(), on); }

    // Absent means never set, so the default applies; empty means turned off.
    std::wstring Hotkey() { return Settings::Has(L"Hotkey") ? Settings::Str(L"Hotkey") : L"Ctrl+Alt+C"; }
    bool HotkeyFailed() { return hotkeyFailed; }

    static bool RegisterPicker() {
        UnregisterHotKey(tray, HotkeyPicker);
        UINT mods, vk;
        if (Paths::Demo || !Hotkeys::Parse(Hotkey(), mods, vk)) { hotkeyFailed = false; return true; }
        hotkeyFailed = !RegisterHotKey(tray, HotkeyPicker, mods | MOD_NOREPEAT, vk);
        return !hotkeyFailed;
    }
    bool SetHotkey(const std::wstring& combo) { Settings::Set(L"Hotkey", combo); return RegisterPicker(); }
    void SuspendHotkey() { UnregisterHotKey(tray, HotkeyPicker); }
    void ResumeHotkey() { RegisterPicker(); }

    bool AccountHotkeys() { return Settings::Flag(L"AccountHotkeys", true); }
    std::vector<int> AccountHotkeysTaken() { return accountTaken; }
    static void RegisterAccounts() {
        accountTaken.clear();
        for (int d = 1; d <= 9; d++) UnregisterHotKey(tray, HotkeyAccount + d);
        if (!AccountHotkeys() || Paths::Demo) return;
        for (int d = 1; d <= 9; d++)
            if (!RegisterHotKey(tray, HotkeyAccount + d, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, '0' + d)) accountTaken.push_back(d);
    }
    void SetAccountHotkeys(bool on) { Settings::Set(L"AccountHotkeys", on); RegisterAccounts(); }

    void SaveAutoOpen() {
        std::vector<std::wstring> ids;
        for (auto& i : items) if (i.autoOpen) ids.push_back(i.p.id);
        Settings::SetList(L"AutoOpen", ids);
    }

    void ToggleAutoOpen(const std::wstring& id) {
        if (auto it = Find(id)) {
            it->autoOpen = !it->autoOpen;
            SaveAutoOpen();
            if (it->autoOpen && !Autostart()) SetAutostart(true);
            RedrawAll();
        }
    }

    // ------------------------------------------------------------ tray

    static void AddIcon() {
        NOTIFYICONDATAW d{ sizeof d };
        d.hWnd = tray; d.uID = 1; d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        d.uCallbackMessage = WM_TRAY; d.hIcon = smallIcon;
        wcscpy_s(d.szTip, AppTitle());
        iconAdded = Shell_NotifyIconW(NIM_ADD, &d) != 0;
        d.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &d);
    }

    static std::function<void()> balloonClick;

    void OnUi(std::function<void()> f) {
        auto p = new std::function<void()>(std::move(f));
        if (!PostMessageW(tray, WM_RUN, 0, (LPARAM)p)) delete p;
    }

    void Notify(const std::wstring& title, const std::wstring& text, bool error, std::function<void()> onClick) {
        if (!iconAdded) return;
        balloonClick = std::move(onClick);
        NOTIFYICONDATAW d{ sizeof d };
        d.hWnd = tray; d.uID = 1; d.uFlags = NIF_INFO;
        wcsncpy_s(d.szInfoTitle, title.c_str(), _TRUNCATE);
        wcsncpy_s(d.szInfo, text.c_str(), _TRUNCATE);
        d.dwInfoFlags = (error ? NIIF_ERROR : NIIF_INFO) | NIIF_NOSOUND;
        Shell_NotifyIconW(NIM_MODIFY, &d);
    }

    // Everything drawn picks the language up on its next frame; what Windows holds on to
    // (window titles, the tray tip, the jump list, "Main") is updated here.
    void SetLanguage(const std::wstring& choice) {
        L10n::Choose(choice);
        if (iconAdded) {
            NOTIFYICONDATAW d{ sizeof d };
            d.hWnd = tray; d.uID = 1; d.uFlags = NIF_TIP | NIF_SHOWTIP;
            wcscpy_s(d.szTip, AppTitle());
            Shell_NotifyIconW(NIM_MODIFY, &d);
        }
        if (HWND h = Picker::Handle()) SetWindowTextW(h, AppTitle());
        Refresh();
    }

    // The tray's right-click menu: native, so it looks and behaves like every other one.
    static void TrayMenu() {
        // Native menus keep dispatching refresh messages. Bind every command to
        // the account shown when the menu opened, rather than a live list index.
        const auto menuItems = items;
        WinShell::DarkMenus(Gfx::T.dark);
        HMENU m = CreatePopupMenu();
        int n = 0;
        for (auto& i : menuItems) {
            auto label = i.name + (i.index <= 9 ? Util::Format(L"\tCtrl+Alt+%d", i.index) : L"");
            AppendMenuW(m, MF_STRING | (i.running() ? MF_CHECKED : 0), 100 + n++, label.c_str());
        }
        // Restart and Close: one entry per open account, and all of them at once when there are several.
        std::vector<std::wstring> open;
        for (auto& i : menuItems) if (i.running()) open.push_back(i.p.id);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        auto perAccount = [&](UINT base, UINT all, const wchar_t* label) {
            if (open.empty()) { AppendMenuW(m, MF_STRING | MF_GRAYED, 0, label); return; }
            HMENU sub = CreatePopupMenu();
            for (size_t k = 0; k < menuItems.size(); k++) if (menuItems[k].running()) AppendMenuW(sub, MF_STRING, base + k, menuItems[k].name.c_str());
            if (open.size() > 1) {
                AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(sub, MF_STRING, all, Tr(L"All open", L"Все открытые", L"Tous les comptes ouverts"));
            }
            AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, label);
        };
        perAccount(200, 5, Tr(L"Restart Claude", L"Перезапустить Claude", L"Redémarrer Claude"));
        perAccount(300, 6, Tr(L"Close Claude", L"Закрыть Claude", L"Fermer Claude"));
        HMENU code = CreatePopupMenu();
        for (size_t k = 0; k < menuItems.size(); k++)
            AppendMenuW(code, MF_STRING | (codeBusy ? MF_GRAYED : 0) | (menuItems[k].p.id == codeProfile ? MF_CHECKED : 0), 400 + k, menuItems[k].name.c_str());
        if (!codeProfile.empty()) {
            AppendMenuW(code, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(code, MF_STRING | (codeBusy ? MF_GRAYED : 0), 7, Tr(L"Restore previous login", L"Вернуть прежний вход", L"Rétablir la connexion précédente"));
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)code, Tr(L"Claude Code default account", L"Аккаунт Claude Code по умолчанию", L"Compte Claude Code par défaut"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        auto up = Update::State();
        if (up == Update::Phase::Ready) AppendMenuW(m, MF_STRING, 8, Util::Format(Tr(L"Update to %s", L"Обновить до %s", L"Mettre à jour vers %s"), Update::Latest().c_str()).c_str());
        else if (up == Update::Phase::Downloading || up == Update::Phase::Installing) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, Tr(L"Updating…", L"Обновляется…", L"Mise à jour…"));
        AppendMenuW(m, MF_STRING, 1, Tr(L"Show accounts", L"Открыть окно выбора", L"Afficher les comptes"));
        AppendMenuW(m, MF_STRING, 2, Tr(L"Add account…", L"Добавить аккаунт…", L"Ajouter un compte…"));
        AppendMenuW(m, MF_STRING, 3, Tr(L"Settings", L"Настройки", L"Paramètres"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 4, Tr(L"Quit switcher", L"Закрыть переключатель", L"Quitter"));
        SetMenuDefaultItem(m, 1, FALSE);
        POINT pt; GetCursorPos(&pt);
        SetForegroundWindow(tray);
        int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, tray, nullptr);
        PostMessageW(tray, WM_NULL, 0, 0);
        DestroyMenu(m);
        if (cmd >= 100 && cmd - 100 < (int)menuItems.size()) { auto id = menuItems[cmd - 100].p.id; if (Find(id)) Launch({ id }, false); }
        else if (cmd >= 200 && cmd - 200 < (int)menuItems.size()) { auto id = menuItems[cmd - 200].p.id; if (Find(id)) Restart({ id }); }
        else if (cmd >= 300 && cmd - 300 < (int)menuItems.size()) { auto id = menuItems[cmd - 300].p.id; if (Find(id)) Close({ id }); }
        else if (cmd >= 400 && cmd - 400 < (int)menuItems.size()) UseForCode(menuItems[cmd - 400].p.id);
        else if (cmd == 5) Restart(open);
        else if (cmd == 6) Close(open);
        else if (cmd == 7) UseForCode(L"");
        else if (cmd == 8) Update::Install();
        else if (cmd == 1) ShowPicker();
        else if (cmd == 2) AddAccount();
        else if (cmd == 3) ShowSettings();
        else if (cmd == 4) Exit();
    }

    // ------------------------------------------------------------ refresh

    static void Merge(const std::vector<Profile>& list, bool statusKnown) {
        auto autoOpen = Settings::List(L"AutoOpen");
        std::set<std::wstring> autoSet; for (auto& a : autoOpen) autoSet.insert(Util::Lower(a));
        std::vector<Item> next;
        ULONGLONG now = GetTickCount64();
        for (size_t k = 0; k < list.size(); k++) {
            Item it;
            if (auto old = Find(list[k].id)) it = *old;
            it.p = list[k];
            if (!statusKnown && Find(list[k].id)) it.p.pid = Find(list[k].id)->p.pid;
            it.name = Core::DisplayName(it.p);
            it.letters = Core::BadgeLetter(it.name);
            it.color = it.p.isDefault ? RGB(217, 119, 87) : Core::ProfileColor(it.p.id);
            it.index = (int)k + 1;
            it.autoOpen = autoSet.count(Util::Lower(it.p.id)) > 0;
            if (it.launching && ((it.p.pid && it.p.pid != it.endingPid) || now - it.launchAt > 20000)) { it.launching = false; it.endingPid = 0; }
            if (it.closing && statusKnown && (!it.p.pid || now - it.launchAt > 20000)) it.closing = false;
            next.push_back(it);
        }
        items.swap(next);
        WinShell::UpdateJumpList(Profiles());
        if (statusKnown) WinShell::SplitUpdate(Profiles(), SplitTaskbar());
        RedrawAll();
    }

    // Profile list and running state, off the UI thread. Calls coalesce.
    void Refresh() {
        if (refreshing) { refreshAgain = true; return; }
        refreshing = true;
        std::thread([] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto list = new std::vector<Profile>(Core::ProfileList(true));
            CoUninitialize();
            if (!PostMessageW(tray, WM_REFRESHED, 0, (LPARAM)list)) delete list;
        }).detach();
    }

    // ------------------------------------------------------------ windows

    void ShowPicker(bool atSignIn) {
        Flyout::Hide();
        std::vector<std::wstring> autoOpen;
        if (atSignIn) for (auto& i : items) if (i.autoOpen) autoOpen.push_back(i.p.id);
        Picker::Show(atSignIn, autoOpen);
        Refresh();
    }

    void ClosePicker() {
        Picker::Close();
        if (!KeepInTray()) Exit();
    }

    void ShowSettings() { Flyout::Hide(); SettingsWin::Show(); Refresh(); }

    void ThemeChanged() {
        Gfx::ApplyTheme();
        WinShell::DarkMenus(Gfx::T.dark);
        Picker::Restyle(); Flyout::Restyle(); SettingsWin::Restyle(); Dialogs::RestyleAll();
    }

    void Exit() {
        WinShell::SplitShutdown();
        if (iconAdded) { NOTIFYICONDATAW d{ sizeof d }; d.hWnd = tray; d.uID = 1; Shell_NotifyIconW(NIM_DELETE, &d); iconAdded = false; }
        PostQuitMessage(0);
    }

    static HWND Owner(HWND w) { return w && IsWindowVisible(w) ? w : Picker::Visible() ? Picker::Handle() : nullptr; }

    // ------------------------------------------------------------ actions

    struct LaunchResult { std::vector<std::wstring> errors; bool closing = false; };

    void Launch(const std::vector<std::wstring>& all, bool fromPicker) {
        std::vector<std::wstring> ids;   // an account being deleted is not opened again
        for (auto& id : all) { auto it = Find(id); if (!it || !it->deleting) ids.push_back(id); }
        if (ids.empty()) return;
        for (auto& id : ids) if (auto it = Find(id)) if (!it->running()) { it->launching = true; it->launchAt = GetTickCount64(); }
        RedrawAll();
        std::thread([ids] {
            auto r = new LaunchResult();
            for (auto& id : ids) {
                try { Core::Start(id); }
                catch (const std::wstring& e) { r->errors.push_back(e); Core::Log(e); }
                catch (...) { r->errors.push_back(Util::Format(Tr(L"Couldn't open %s", L"Не удалось открыть %s", L"Impossible d’ouvrir %s"), Util::Q(id).c_str())); }
            }
            if (!PostMessageW(tray, WM_LAUNCHED, 0, (LPARAM)r)) delete r;
        }).detach();
        // A moment for the card to show it is starting, then out of the way.
        if (fromPicker && HideAfterLaunch()) SetTimer(tray, TimerHide, 450, nullptr);
    }

    void Restart(const std::vector<std::wstring>& ids) {
        if (ids.empty()) return;
        for (auto& id : ids) if (auto it = Find(id)) { it->launching = true; it->launchAt = GetTickCount64(); it->endingPid = it->p.pid; }
        RedrawAll();
        std::thread([ids] {
            auto r = new LaunchResult();
            for (auto& id : ids) {
                try { Core::Restart(id); }
                catch (const std::wstring& e) { r->errors.push_back(e); Core::Log(e); }
                catch (...) { r->errors.push_back(Util::Format(Tr(L"Couldn't restart %s", L"Не удалось перезапустить %s", L"Impossible de redémarrer %s"), Util::Q(id).c_str())); }
            }
            if (!PostMessageW(tray, WM_LAUNCHED, 0, (LPARAM)r)) delete r;
        }).detach();
    }

    void Close(const std::vector<std::wstring>& ids) {
        if (ids.empty()) return;
        for (auto& id : ids) if (auto it = Find(id)) if (it->running()) { it->closing = true; it->launchAt = GetTickCount64(); }
        RedrawAll();
        std::thread([ids] {
            auto r = new LaunchResult(); r->closing = true;
            for (auto& id : ids) {
                try { Core::Close(id); }
                catch (const std::wstring& e) { r->errors.push_back(e); Core::Log(e); }
                catch (...) { r->errors.push_back(Util::Format(Tr(L"Couldn't close %s", L"Не удалось закрыть %s", L"Impossible de fermer %s"), Util::Q(id).c_str())); }
            }
            if (!PostMessageW(tray, WM_LAUNCHED, 0, (LPARAM)r)) delete r;
        }).detach();
    }

    void AddAccount() {
        // The new account's sign-in may finish in the browser, and that only comes back to it
        // once the switcher handles claude:// links. Without that the sign-in is lost, so this
        // asks on every add until it is set up.
        if (!Paths::Demo && !Core::LinksRouted()) {
            if (Dialogs::Ask(Owner(nullptr), Tr(L"Let sign-in come back to this account", L"Чтобы вход вернулся в этот аккаунт", L"Terminer la connexion dans ce compte"),
                             Tr(L"Signing in with Google or single sign-on finishes in the browser, and Windows sends the way back to the main account. "
                                L"In the Settings page that opens, choose Claude Profile Switcher for CLAUDE: then it comes back to the account you started it in. This is needed once.",
                                L"Вход через Google или единый вход завершается в браузере, и Windows отправляет возврат в основной аккаунт. "
                                L"В открывшихся параметрах выберите Claude Profile Switcher для CLAUDE: тогда вход вернётся в тот аккаунт, из которого начат. Это нужно один раз.",
                                L"La connexion Google ou SSO se termine dans le navigateur. Windows revient ensuite au compte principal. "
                                L"Dans les paramètres qui s’ouvrent, choisissez Claude Profile Switcher pour CLAUDE afin de revenir au compte qui a lancé la connexion. Ce réglage ne se fait qu’une fois."),
                             Tr(L"Open Settings", L"Открыть параметры", L"Ouvrir les paramètres"), false, Tr(L"Not now", L"Не сейчас", L"Plus tard")))
                Core::ChooseLinkHandler();
        }
        std::thread([] {
            Profile* p = nullptr;
            try { p = new Profile(Core::AddAccount()); }
            catch (const std::wstring& e) { Core::Log(L"Add account: " + e); }
            catch (const std::exception& e) { Core::Log(Util::Format(L"Add account: %S", e.what())); }
            catch (...) { Core::Log(L"Add account: unknown error"); }
            PostMessageW(tray, WM_ADDED, 0, (LPARAM)p);
        }).detach();
    }

    // Started from the message loop rather than right away: a menu that has just closed
    // hands focus back to its window a moment later, which would end the edit at once.
    void BeginRename(const std::wstring& id) { pendingRename = id; PostMessageW(tray, WM_RENAME, 0, 0); }

    void CommitRename(const std::wstring& id, const std::wstring& raw) {
        auto it = Find(id);
        if (!it) return;
        std::wstring name = raw;
        while (!name.empty() && name.back() == L' ') name.pop_back();
        while (!name.empty() && name.front() == L' ') name.erase(0, 1);
        if (name.empty() || name == it->name) return;
        if (it->p.isDefault && (name == L"Main" || name == L"Основной")) name = Core::DefaultId;   // back to its own name
        try {
            auto profile = it->p;
            auto renamed = Core::Rename(profile, name);
            it = Find(renamed.id);
            if (!it) { Refresh(); return; }
            it->p = renamed; it->name = Core::DisplayName(renamed); it->letters = Core::BadgeLetter(it->name);
            WinShell::UpdateJumpList(Profiles());
            RedrawAll();
        } catch (const std::wstring& e) { Dialogs::Info(Owner(nullptr), Tr(L"Couldn't rename", L"Не удалось переименовать", L"Impossible de renommer"), e); }
    }

    struct DeleteResult { std::wstring id, error; };

    void Delete(std::wstring id, HWND owner) {
        auto it = Find(id);
        if (!it || it->p.isDefault || it->deleting) return;
        auto name = it->name;
        std::wstring text = Tr(L"This signs the account out on this PC. Its profile folder, saved sign-in and shortcuts are deleted; other accounts stay",
                               L"Вы выйдете из этого аккаунта на этом компьютере. Папка профиля, сохранённый вход и ярлыки удалятся, остальные аккаунты останутся", L"Ce compte sera déconnecté de ce PC. Son dossier de profil, sa connexion enregistrée et ses raccourcis seront supprimés. Les autres comptes seront conservés");
        if (id == codeProfile) text = Tr(L"Claude Code goes back to its previous login. ", L"Claude Code вернётся к прежнему входу. ", L"Claude Code rétablira sa connexion précédente. ") + text;
        if (it->running()) text = Tr(L"Its Claude window and Claude Code sessions will be closed first. ", L"Сначала закроются его окно Claude и сеансы Claude Code. ", L"La fenêtre Claude et les sessions Claude Code de ce compte seront d’abord fermées. ") + text;
        if (!Dialogs::Ask(Owner(owner), Util::Format(Tr(L"Delete %s?", L"Удалить %s?", L"Supprimer %s ?"), Util::Q(name).c_str()), text, Tr(L"Delete", L"Да, удалить", L"Supprimer"), true)) return;
        it = Find(id);   // the list may have been rebuilt while the dialog was open
        if (!it || it->deleting) return;
        it->deleting = true; it->checked = false;
        RedrawAll();
        // A profile is thousands of files; deleting them must not freeze the windows.
        auto p = it->p;
        bool code = id == codeProfile;
        std::thread([p, code] {
            auto r = new DeleteResult{ p.id };
            try { Core::Delete(p); }
            catch (const std::wstring& e) { r->error = e; }
            catch (const std::exception& e) { r->error = Util::Format(L"%S", e.what()); }
            catch (...) { r->error = Tr(L"Something went wrong", L"Что-то пошло не так", L"Une erreur est survenue"); }
            // A Code default that no longer exists would leave Code on that account's token.
            if (code && r->error.empty()) {
                try { CodeAuth::Restore(); }
                catch (const std::wstring& e) { Core::Log(L"Delete " + p.id + L": Claude Code login: " + e); }
                catch (...) {}
            }
            if (!PostMessageW(tray, WM_DELETED, 0, (LPARAM)r)) delete r;
        }).detach();
    }

    void CopyChats(HWND owner, const std::vector<CodeSession>& picked, const std::wstring& targetId) {
        auto t = Find(targetId);
        if (!t) return;
        auto name = t->name; bool live = t->running();
        auto store = Core::CodeSessionStore(t->p);
        if (store.empty()) {
            Dialogs::Info(owner, Util::Format(Tr(L"Claude Code hasn't been used in %s yet", L"В %s ещё не открывали Claude Code", L"Claude Code n’a pas encore été utilisé dans %s"), Util::Q(name).c_str()),
                          Tr(L"Open this account, sign in and visit the Code tab once. Then try again", L"Откройте этот аккаунт, войдите и один раз зайдите на вкладку Code. Потом повторите перенос", L"Ouvrez ce compte, connectez-vous et ouvrez l’onglet Code une fois, puis réessayez"));
            return;
        }
        if (live && !Dialogs::Ask(owner, Util::Format(Tr(L"%s is open", L"%s сейчас открыт", L"%s est ouvert"), Util::Q(name).c_str()),
                                  Tr(L"The copied chats appear once you close and reopen that Claude window", L"Скопированные чаты появятся, когда вы закроете и снова откроете это окно Claude", L"Les conversations copiées apparaîtront après le redémarrage de cette fenêtre Claude"),
                                  Tr(L"Copy", L"Скопировать", L"Copier"))) return;
        int copied = 0, skipped = 0;
        try { for (auto& s : picked) { if (Core::CopyCodeSession(s, store)) copied++; else skipped++; } }
        catch (const std::wstring& e) { Dialogs::Info(owner, Tr(L"Couldn't move the chats", L"Перенос не удался", L"Impossible de copier les conversations"), e); return; }
        auto title = Tr(L"Copied: ", L"Скопировано: ", L"Copie terminée : ") + Util::Count(copied, L"chat", L"chats", L"чат", L"чата", L"чатов", L"conversation", L"conversations");
        auto text = skipped ? Util::Format(Tr(L"%s already in %s", L"Ещё %s в %s", L"%s déjà dans %s"), Util::Count(skipped, L"chat was", L"chats were", L"чат уже был", L"чата уже были", L"чатов уже были", L"conversation était", L"conversations étaient").c_str(), Util::Q(name).c_str())
                            : Util::Format(Tr(L"They are now in %s too", L"Теперь они есть и в %s", L"Les conversations sont également dans %s"), Util::Q(name).c_str());
        if (copied && !live) { if (Dialogs::Ask(owner, title, text, Util::Format(Tr(L"Open %s", L"Открыть %s", L"Ouvrir %s"), Util::Q(name).c_str()), false, Tr(L"Later", L"Позже", L"Plus tard"))) Launch({ targetId }, true); }
        else Dialogs::Info(owner, title, text);
    }

    // The ⋯ menu of an account card. Native, so it has the system's look, animation and
    // keyboard behaviour; uxtheme's dark mode makes it follow the theme.
    void ShowMenu(std::wstring id, POINT at, HWND owner) {
        // The caller often passes Item::p.id. Own it across the menu's nested
        // message loop: a refresh replaces and frees the entire item vector.
        auto it = Find(id);
        if (!it || it->deleting) return;
        WinShell::DarkMenus(Gfx::T.dark);
        WinShell::AllowDark(owner, Gfx::T.dark);
        HMENU m = CreatePopupMenu();
        auto key = it->index <= 9 ? Util::Format(L"\t%d", it->index) : L"";
        AppendMenuW(m, MF_STRING, 1, ((it->running() ? Tr(L"Switch to window", L"Перейти к окну", L"Afficher la fenêtre") : Tr(L"Open", L"Открыть", L"Ouvrir")) + key).c_str());
        AppendMenuW(m, MF_STRING | (it->running() ? 0 : MF_GRAYED), 8, Tr(L"Restart\tCtrl+R", L"Перезапустить\tCtrl+R", L"Redémarrer\tCtrl+R"));
        AppendMenuW(m, MF_STRING | (it->running() ? 0 : MF_GRAYED), 9, Tr(L"Close Claude", L"Закрыть Claude", L"Fermer Claude"));
        AppendMenuW(m, MF_STRING | (it->autoOpen ? MF_CHECKED : 0), 2, Tr(L"Open when Windows starts", L"Открывать при входе в Windows", L"Ouvrir au démarrage de Windows"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (codeBusy ? MF_GRAYED : 0) | (id == codeProfile ? MF_CHECKED : 0), 10, Tr(L"Use for Claude Code", L"Использовать для Claude Code", L"Utiliser pour Claude Code"));
        if (id == codeProfile) AppendMenuW(m, MF_STRING | (codeBusy ? MF_GRAYED : 0), 11, Tr(L"Restore previous Code login", L"Вернуть прежний вход Code", L"Rétablir la connexion Code précédente"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 3, Tr(L"Rename\tF2", L"Переименовать\tF2", L"Renommer\tF2"));
        AppendMenuW(m, MF_STRING, 4, Tr(L"Desktop shortcut", L"Ярлык на рабочий стол", L"Raccourci sur le Bureau"));
        AppendMenuW(m, MF_STRING, 5, Tr(L"Move Code chats…", L"Перенести чаты Code…", L"Copier les conversations Code…"));
        AppendMenuW(m, MF_STRING, 6, Tr(L"Show profile folder", L"Показать папку профиля", L"Afficher le dossier du profil"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (it->p.isDefault ? MF_GRAYED : 0), 7, Tr(L"Delete…\tDel", L"Удалить…\tDel", L"Supprimer…\tSuppr"));
        SetMenuDefaultItem(m, 1, FALSE);
        int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, owner, nullptr);
        DestroyMenu(m);
        it = Find(id);
        if (!it) return;
        switch (cmd) {
        case 1: Launch({ id }, true); break;
        case 2: ToggleAutoOpen(id); break;
        case 3: BeginRename(id); break;
        case 4: {
            auto profile = it->p;
            Core::CreateProfileShortcut(profile, Paths::Desktop());
            Notify(Tr(L"Shortcut created", L"Ярлык готов", L"Raccourci créé"), Util::Format(Tr(L"%s is on the desktop", L"%s на рабочем столе", L"%s est sur le Bureau"), Util::Q(L"Claude - " + profile.name).c_str()));
            break;
        }
        case 5: Dialogs::Transfer(owner, id); break;
        case 6:
            if (Util::IsDir(it->p.path)) ShellExecuteW(nullptr, L"open", it->p.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else Dialogs::Info(owner, Tr(L"No folder yet", L"Папки пока нет", L"Aucun dossier pour le moment"), Tr(L"It appears when the account is opened for the first time", L"Она появится, когда аккаунт откроется в первый раз", L"Le dossier sera créé à la première ouverture du compte"));
            break;
        case 7: Delete(id, owner); break;
        case 8: Restart({ id }); break;
        case 9: Close({ id }); break;
        case 10: UseForCode(id); break;
        case 11: UseForCode(L""); break;
        }
    }

    // ------------------------------------------------------------ messages

    static ULONGLONG trayDoubleAt = 0;

    static LRESULT CALLBACK TrayProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        switch (m) {
        case WM_TRAY:
            switch (LOWORD(l)) {
            // Version 4 also sends the raw button messages; reacting to those as well would
            // open and immediately close the flyout.
            case NIN_SELECT: case NIN_KEYSELECT:
                // The shell can follow a double click with one more select; it must not reopen the flyout.
                if (GetTickCount64() - trayDoubleAt < GetDoubleClickTime()) return 0;
                Flyout::Toggle(); return 0;
            // The first click of the two has opened the flyout already; the double click swaps it for the window.
            case WM_LBUTTONDBLCLK: trayDoubleAt = GetTickCount64(); Flyout::Hide(); ShowPicker(); return 0;
            case WM_CONTEXTMENU: TrayMenu(); return 0;
            case NIN_BALLOONUSERCLICK: if (auto f = std::move(balloonClick)) { balloonClick = nullptr; f(); } return 0;
            case NIN_BALLOONTIMEOUT: case NIN_BALLOONHIDE: balloonClick = nullptr; return 0;
            }
            return 0;
        case WM_HOTKEY:
            if (w == HotkeyPicker) { if (Picker::Visible() && Picker::Active()) ClosePicker(); else ShowPicker(); }
            else if (w > HotkeyAccount && w <= HotkeyAccount + 9) {
                int d = (int)w - HotkeyAccount;
                for (auto& i : items) if (i.index == d) Launch({ i.p.id }, false);
            }
            return 0;
        case WM_REFRESHED: {
            auto list = (std::vector<Profile>*)l;
            refreshing = false;
            Merge(*list, true);
            delete list;
            if (refreshAgain) { refreshAgain = false; Refresh(); }
            return 0;
        }
        case WM_LAUNCHED: {
            auto r = (LaunchResult*)l;
            if (!r->errors.empty()) {
                for (auto& i : items) i.launching = i.closing = false;
                auto title = r->closing ? Tr(L"Couldn't close Claude", L"Не удалось закрыть Claude", L"Impossible de fermer Claude") : Tr(L"Couldn't open Claude", L"Не удалось открыть Claude", L"Impossible d’ouvrir Claude");
                if (Picker::Visible()) Dialogs::Info(Picker::Handle(), title, r->errors[0]);
                else Notify(title, r->errors[0], true);
            }
            delete r;
            Refresh();
            // The window takes a few seconds to appear; look again until it has.
            SetTimer(tray, TimerSoon, 2500, nullptr);
            return 0;
        }
        case WM_ADDED: {
            auto p = (Profile*)l;
            if (!p) { Dialogs::Info(Owner(nullptr), Tr(L"Couldn't add an account", L"Не удалось добавить аккаунт", L"Impossible d’ajouter un compte"), Tr(L"Details were written to ", L"Подробности записаны в ", L"Les détails sont dans ") + Paths::Log); return 0; }
            auto id = p->id;
            std::vector<Profile> list; for (auto& i : items) list.push_back(i.p);
            list.push_back(*p); delete p;
            Merge(list, false);
            if (auto it = Find(id)) { it->launching = true; it->launchAt = GetTickCount64(); }
            ShowPicker();
            Picker::NewAccountHint(id);
            BeginRename(id);
            Refresh();
            return 0;
        }
        case WM_DELETED: {
            auto r = (DeleteResult*)l;
            if (r->error.empty()) {
                if (auto it = Find(r->id)) items.erase(items.begin() + (it - items.data()));
                SaveAutoOpen();
                WinShell::UpdateJumpList(Profiles());
                RedrawAll();
                UpdateCode(L"", false);
            } else {
                if (auto it = Find(r->id)) it->deleting = false;
                RedrawAll();
                Dialogs::Info(Owner(nullptr), Tr(L"Couldn't delete", L"Не удалось удалить", L"Impossible de supprimer"), r->error);
            }
            delete r;
            Refresh();
            return 0;
        }
        case WM_CODE_AUTH: {
            auto r = (CodeResult*)l;
            codeBusy = false;
            bool changed = codeProblem != r->error;
            codeProfile = r->profile; codeProblem = r->error;
            if (!r->error.empty() && (r->requested || changed)) {
                if (r->requested) Dialogs::Info(Owner(nullptr), Tr(L"Claude Code", L"Claude Code", L"Claude Code"), r->error);
                else Notify(L"Claude Code", r->error, true);
            } else if (r->requested && r->error.empty()) {
                auto it = Find(codeProfile);
                auto text = it ? Util::Format(Tr(L"New Claude Code sessions use %s. Restart any running Code session to apply", L"Новые сеансы Claude Code используют %s. Уже работающий Code нужно перезапустить", L"Les nouvelles sessions Claude Code utilisent %s. Redémarrez les sessions Code en cours pour appliquer le changement"), Util::Q(it->name).c_str())
                               : std::wstring(Tr(L"The previous Claude Code login is active again", L"Прежний вход Claude Code снова активен", L"La connexion précédente de Claude Code est de nouveau active"));
                Notify(L"Claude Code", text);
            }
            delete r; RedrawAll(); return 0;
        }
        case WM_RENAME:
            if (!pendingRename.empty()) { auto id = pendingRename; pendingRename.clear(); Picker::Rename(id); }
            return 0;
        case WM_RUN: { auto f = (std::function<void()>*)l; (*f)(); delete f; return 0; }
        case WM_SIGNAL:
            if (w == 0) ShowPicker();
            else if (w == 1) Exit();
            else if (w == 2) { ShowPicker(); AddAccount(); }
            return 0;
        case WM_TIMER:
            if (w == TimerRefresh) {
                bool busy = Picker::Visible() || Flyout::Visible() || SettingsWin::Visible();
                for (auto& i : items) busy |= i.launching || i.closing;
                if (busy) Refresh();
            } else if (w == TimerSoon) {
                KillTimer(h, TimerSoon);
                bool pending = false; for (auto& i : items) pending |= i.launching || i.closing;
                Refresh();
                if (pending) SetTimer(h, TimerSoon, 3000, nullptr);
            } else if (w == TimerCode) {
                UpdateCode(L"", false);
            } else if (w == TimerUpdate) {
                SetTimer(h, TimerUpdate, 6 * 60 * 60 * 1000, nullptr);
                if (Update::Auto()) Update::Check(false);
            } else if (w == TimerHide) {
                KillTimer(h, TimerHide);
                if (Picker::Visible()) ClosePicker();
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (l && wcscmp((const wchar_t*)l, L"ImmersiveColorSet") == 0) ThemeChanged();
            return 0;
        }
        if (m == taskbarCreated) { AddIcon(); return 0; }   // Explorer restarted
        return DefWindowProcW(h, m, w, l);
    }

    // Single-instance requests from other copies arrive as events, turned into messages here.
    static void Watch(HANDLE e, WPARAM which) {
        HANDLE wait;
        RegisterWaitForSingleObject(&wait, e, [](PVOID p, BOOLEAN) { PostMessageW(tray, WM_SIGNAL, (WPARAM)p, 0); }, (PVOID)which, INFINITE, WT_EXECUTEDEFAULT);
    }

    void Start(StartMode mode) {
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSEXW wc{ sizeof wc };
        wc.lpfnWndProc = TrayProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"ClaudeProfileSwitcherTray";
        RegisterClassExW(&wc);
        tray = CreateWindowExW(0, wc.lpszClassName, L"ClaudeProfileSwitcherTray", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        smallIcon = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        AddIcon();
        RegisterPicker();
        RegisterAccounts();
        // Keeps the claude:// handler pointing at this exe, and takes over the one left by the
        // PowerShell version; a few registry writes.
        Core::RegisterLinks();
        // Finishes any delete a locked file held up last time; off the UI thread.
        std::thread([] { Core::SweepDeleted(); }).detach();
        WinShell::DarkMenus(Gfx::T.dark);

        showEvt = CreateEventW(nullptr, FALSE, FALSE, Core::ShowEvent);
        exitEvt = CreateEventW(nullptr, FALSE, FALSE, Core::ExitEvent);
        addEvt = CreateEventW(nullptr, FALSE, FALSE, Core::AddEvent);
        // We own the single-instance mutex, so anything still pending was meant for a copy that is gone.
        ResetEvent(exitEvt); ResetEvent(addEvt);
        Watch(showEvt, 0); Watch(exitEvt, 1); Watch(addEvt, 2);

        // Names come up at once; running state and limits follow a moment later.
        Merge(Core::ProfileList(true), true);
        SetTimer(tray, TimerRefresh, 2000, nullptr);
        try { codeProfile = CodeAuth::Selected(); } catch (const std::wstring& e) { codeProblem = e; }
        SetTimer(tray, TimerCode, 15000, nullptr);
        UpdateCode(L"", false);
        // The first look for a new version waits until start-up has settled.
        SetTimer(tray, TimerUpdate, 10000, nullptr);
        Update::Cleanup();

        if (mode == StartMode::Window) ShowPicker();
        else if (mode == StartMode::Startup) {
            std::vector<std::wstring> autoIds; std::vector<std::wstring> names;
            for (auto& i : items) if (i.autoOpen) { autoIds.push_back(i.p.id); names.push_back(i.name); }
            if (AskAtStartup()) ShowPicker(true);
            else if (!autoIds.empty()) { Launch(autoIds, false); Notify(AppTitle(), Tr(L"Opening ", L"Открываю ", L"Ouverture de ") + Util::Names(names)); }
        }
    }
}

// ================================================================ hotkey text

namespace Hotkeys {
    static std::wstring KeyName(UINT vk) {
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::wstring(1, (wchar_t)vk);
        if (vk >= VK_F1 && vk <= VK_F24) return Util::Format(L"F%d", vk - VK_F1 + 1);
        switch (vk) {
        case VK_SPACE: return L"Space"; case VK_OEM_COMMA: return L","; case VK_OEM_PERIOD: return L".";
        case VK_OEM_3: return L"`"; case VK_OEM_MINUS: return L"-"; case VK_OEM_PLUS: return L"=";
        case VK_INSERT: return L"Insert"; case VK_HOME: return L"Home"; case VK_END: return L"End";
        case VK_PRIOR: return L"PageUp"; case VK_NEXT: return L"PageDown";
        }
        return Util::Format(L"0x%02X", vk);
    }

    std::wstring FromKeys(UINT mods, UINT vk) {
        std::wstring s;
        if (mods & MOD_CONTROL) s += L"Ctrl+";
        if (mods & MOD_ALT) s += L"Alt+";
        if (mods & MOD_SHIFT) s += L"Shift+";
        if (mods & MOD_WIN) s += L"Win+";
        return s + KeyName(vk);
    }

    bool Parse(const std::wstring& combo, UINT& mods, UINT& vk) {
        mods = 0; vk = 0;
        if (combo.empty()) return false;
        size_t s = 0;
        while (s <= combo.size()) {
            auto e = combo.find(L'+', s);
            auto part = combo.substr(s, e == std::wstring::npos ? std::wstring::npos : e - s);
            if (part.empty() && e != std::wstring::npos) { part = L"+"; }   // never produced, but harmless
            auto lp = Util::Lower(part);
            if (lp == L"ctrl") mods |= MOD_CONTROL;
            else if (lp == L"alt") mods |= MOD_ALT;
            else if (lp == L"shift") mods |= MOD_SHIFT;
            else if (lp == L"win") mods |= MOD_WIN;
            else if (part.size() == 1) vk = (UINT)towupper(part[0]) == L',' ? VK_OEM_COMMA : part[0] == L'.' ? VK_OEM_PERIOD : (UINT)towupper(part[0]);
            else if (lp.size() > 1 && lp[0] == L'f' && iswdigit(lp[1])) vk = VK_F1 + _wtoi(lp.c_str() + 1) - 1;
            else if (lp == L"space") vk = VK_SPACE;
            else if (lp.rfind(L"0x", 0) == 0) vk = wcstoul(lp.c_str(), nullptr, 16);
            else if (lp == L"oemcomma") vk = VK_OEM_COMMA;   // written by the .NET version
            if (e == std::wstring::npos) break;
            s = e + 1;
        }
        return vk != 0;
    }

    std::wstring Pretty(const std::wstring& combo) {
        std::wstring out;
        for (wchar_t c : combo) { if (c == L'+') out += L" + "; else out += c; }
        return out;
    }
}
