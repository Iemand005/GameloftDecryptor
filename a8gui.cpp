// Win32 editor for Asphalt 8 saves and their decrypted text form.
#include "a8cars.hpp"
#include "a8text.hpp"

// Per-monitor DPI APIs need Windows 10 1607 or newer.
#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

namespace {

namespace txt = a8::text;

enum : int { ID_APPLY = IDOK, ID_OPEN = 100, ID_SAVE, ID_SAVEAS, ID_EXIT, ID_LIST, ID_EDIT, ID_CARS,
             ID_CARLIST, ID_CARID, ID_ADD, ID_REMOVE, ID_CARLABEL };

HWND window, list, edit, button;
txt::Document doc;
std::filesystem::path file;
bool isText = false, dirty = false;
int row = -1;
UINT dpi = 96;
HFONT font;

int px(int v) { return MulDiv(v, dpi, 96); }   // 96-DPI units to pixels

// Takes the window's DPI and gives its children the matching UI font.
void rescale(HWND h) {
    dpi = GetDpiForWindow(h);
    NONCLIENTMETRICSW m{};
    m.cbSize = sizeof m;
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, dpi);
    const HFONT old = font;
    font = CreateFontIndirectW(&m.lfMessageFont);
    for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        SendMessageW(c, WM_SETFONT, WPARAM(font), TRUE);
    if (old) DeleteObject(old);
}

// Moves to the rectangle Windows suggests in WM_DPICHANGED.
void moveTo(HWND h, LPARAM l) {
    const RECT& r = *reinterpret_cast<const RECT*>(l);
    SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void layout() {
    RECT r;
    GetClientRect(window, &r);
    const int width = r.right, height = r.bottom;
    MoveWindow(list, 0, 0, width, height - px(40), TRUE);
    MoveWindow(edit, px(8), height - px(33), width - px(112), px(26), TRUE);
    MoveWindow(button, width - px(96), height - px(33), px(88), px(26), TRUE);
}

std::wstring wide(std::string_view s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string utf8(std::wstring_view w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

void error(const std::exception& e) {
    MessageBoxW(window, wide(e.what()).c_str(), L"Error", MB_ICONERROR);
}

void title() {
    std::wstring t = L"Asphalt 8 Save Editor";
    if (!file.empty()) t = file.filename().wstring() + (dirty ? L"* - " : L" - ") + t;
    SetWindowTextW(window, t.c_str());
}

// Column text of one entry: name, type, value.
std::wstring cell(int i, int column) {
    const std::string line = txt::encode(doc.entries[i]);
    const auto a = line.find('\t'), b = line.find('\t', a + 1);
    if (column == 0) return wide(line.substr(0, a));
    if (column == 1) return wide(line.substr(a + 1, b - a - 1));
    return wide(line.substr(b + 1));
}

void setCell(int i, int column) {
    std::wstring s = cell(i, column);
    ListView_SetItemText(list, i, column, s.data());
}

void show(int i) {
    row = i;
    SetWindowTextW(edit, i < 0 ? L"" : cell(i, 2).c_str());   // also clears EM_GETMODIFY
    EnableWindow(edit, i >= 0);
    EnableWindow(button, i >= 0);
}

// Commits the edit box to the current row. False if the text is invalid.
bool apply() {
    if (row < 0 || !SendMessageW(edit, EM_GETMODIFY, 0, 0)) return true;
    std::wstring value(GetWindowTextLengthW(edit) + 1, L'\0');
    value.resize(GetWindowTextW(edit, value.data(), int(value.size())));
    SendMessageW(edit, EM_SETMODIFY, FALSE, 0);
    try {
        a8::Entry& e = doc.entries[row];
        e = txt::decode(txt::escape(e.name), utf8(cell(row, 1)), utf8(value));
    } catch (const std::exception& e) {
        error(e);
        SendMessageW(edit, EM_SETMODIFY, TRUE, 0);
        return false;
    }
    dirty = true;
    setCell(row, 1);
    setCell(row, 2);
    title();
    return true;
}

void load(const std::filesystem::path& path) {
    try {
        const std::string data = txt::readFile(path);
        const bool text = data.starts_with("#") || data.starts_with("\xEF\xBB\xBF#");
        doc = text ? txt::fromText(data) : txt::fromSave(data);
        isText = text;
        file = path;
    } catch (const std::exception& e) {
        error(e);
        return;
    }
    dirty = false;
    show(-1);
    ListView_DeleteAllItems(list);
    for (int i = 0; i < int(doc.entries.size()); ++i) {
        LVITEMW item{};
        item.iItem = i;
        ListView_InsertItem(list, &item);
        for (int column = 0; column < 3; ++column) setCell(i, column);
    }
    title();
}

bool pick(bool saving, std::filesystem::path& path) {
    wchar_t name[32768] = L"";
    if (saving) lstrcpynW(name, file.c_str(), 32768);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = window;
    o.lpstrFilter = L"All files\0*.*\0";
    o.lpstrFile = name;
    o.nMaxFile = 32768;
    o.Flags = OFN_NOCHANGEDIR | (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(saving ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return false;
    path = name;
    return true;
}

// Keeps the loaded format (save or text). The first overwrite leaves a .bak copy.
bool save(bool choose) {
    if (file.empty() || !apply()) return false;
    std::filesystem::path path = file;
    if (choose && !pick(true, path)) return false;
    try {
        const std::string data = isText ? txt::toText(doc) : txt::toSave(doc);
        if (std::filesystem::exists(path)) {
            std::filesystem::path backup = path;
            backup += L".bak";
            std::filesystem::copy_file(path, backup, std::filesystem::copy_options::skip_existing);
        }
        txt::writeFile(path, data);
    } catch (const std::exception& e) {
        error(e);
        return false;
    }
    file = path;
    dirty = false;
    title();
    return true;
}

// True if it is fine to throw away the current document.
bool discard() {
    if (!apply()) return false;
    if (!dirty) return true;
    const int answer = MessageBoxW(window, L"Save changes?", L"Unsaved changes",
                                   MB_YESNOCANCEL | MB_ICONQUESTION);
    return answer == IDNO || (answer == IDYES && save(false));
}

// ---- Owned cars window -------------------------------------------------------

HWND carWindow;

a8::Entry* find(std::string_view name) {
    for (a8::Entry& e : doc.entries)
        if (e.name == name) return &e;
    return nullptr;
}

std::uint32_t currentCar() {
    const a8::Entry* e = find("currentPlayerCar");
    return e && e->value.size() == 4 ? a8::cars::load32(e->value.data()) : ~0u;
}

void fillCars(const std::vector<a8::cars::Car>& cars) {
    const HWND box = GetDlgItem(carWindow, ID_CARLIST);
    SendMessageW(box, LB_RESETCONTENT, 0, 0);
    for (const auto& c : cars) {
        std::wstring s = L"Car ID " + std::to_wstring(a8::cars::id(c));
        if (a8::cars::id(c) == currentCar()) s += L"  (current)";
        SendMessageW(box, LB_ADDSTRING, 0, LPARAM(s.c_str()));
    }
}

void changeCars(int command) {
    a8::Entry& entry = *find("ownedCars");
    auto cars = a8::cars::parse(entry.value);

    if (command == ID_ADD) {
        BOOL ok = FALSE;
        const UINT carId = GetDlgItemInt(carWindow, ID_CARID, &ok, FALSE);
        if (!ok) throw std::runtime_error("enter a numeric car ID");
        for (const auto& c : cars)
            if (a8::cars::id(c) == carId) throw std::runtime_error("car is already owned");
        cars.push_back(a8::cars::make(carId));
        SetDlgItemTextW(carWindow, ID_CARID, L"");
    } else {
        const auto i = SendDlgItemMessageW(carWindow, ID_CARLIST, LB_GETCURSEL, 0, 0);
        if (i < 0 || i >= LRESULT(cars.size())) return;
        if (a8::cars::id(cars[i]) == currentCar())
            throw std::runtime_error("this is the current car; change currentPlayerCar first");
        cars.erase(cars.begin() + i);
    }

    entry.value = a8::cars::serialize(cars);
    dirty = true;
    const int index = int(&entry - doc.entries.data());
    setCell(index, 2);
    if (index == row) show(row);
    fillCars(cars);
    title();
}

void layoutCars() {
    auto place = [](int id, int x, int y, int width, int height) {
        MoveWindow(GetDlgItem(carWindow, id), px(x), px(y), px(width), px(height), TRUE);
    };
    place(ID_CARLIST, 10, 10, 264, 210);
    place(ID_CARLABEL, 10, 232, 50, 20);
    place(ID_CARID, 62, 228, 120, 26);
    place(ID_ADD, 190, 228, 84, 26);
    place(ID_REMOVE, 10, 264, 130, 26);
    place(IDCANCEL, 190, 264, 84, 26);
}

LRESULT CALLBACK carProc(HWND h, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_DPICHANGED) {
        moveTo(h, l);
        rescale(h);
        layoutCars();
        return 0;
    }
    if (message == WM_COMMAND) {
        const int command = LOWORD(w);
        try {
            if (command == ID_ADD || command == ID_REMOVE) changeCars(command);
        } catch (const std::exception& e) {
            MessageBoxW(h, wide(e.what()).c_str(), L"Owned cars", MB_ICONWARNING);
        }
        if (command == IDCANCEL) SendMessageW(h, WM_CLOSE, 0, 0);
        return 0;
    }
    if (message == WM_CLOSE) {
        EnableWindow(window, TRUE);   // before destroying, so focus returns to us
        DestroyWindow(h);
        carWindow = nullptr;
        rescale(window);              // this window may be on another monitor
        return 0;
    }
    return DefWindowProcW(h, message, w, l);
}

void openCars() {
    if (!apply()) return;
    const a8::Entry* entry = find("ownedCars");
    std::vector<a8::cars::Car> cars;
    try {
        if (!entry || entry->type != 7) throw std::runtime_error("open a profile with ownedCars first");
        cars = a8::cars::parse(entry->value);
    } catch (const std::exception& e) {
        error(e);
        return;
    }

    const HINSTANCE app = GetModuleHandleW(nullptr);
    carWindow = CreateWindowExW(WS_EX_DLGMODALFRAME, L"a8cars", L"Owned cars",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, 0, 0, 0, window, nullptr, app, nullptr);

    auto child = [&](const wchar_t* type, const wchar_t* text, DWORD style, int id) {
        CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 0, 0,
                        carWindow, reinterpret_cast<HMENU>(INT_PTR(id)), app, nullptr);
    };
    child(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT, ID_CARLIST);
    child(L"STATIC", L"Car ID:", 0, ID_CARLABEL);
    child(L"EDIT", L"", WS_BORDER | ES_NUMBER, ID_CARID);
    child(L"BUTTON", L"Add", BS_PUSHBUTTON, ID_ADD);
    child(L"BUTTON", L"Remove selected", BS_PUSHBUTTON, ID_REMOVE);
    child(L"BUTTON", L"Close", BS_PUSHBUTTON, IDCANCEL);

    // Size for the DPI of the monitor the owner is on.
    RECT r;
    GetWindowRect(window, &r);
    RECT size{0, 0, MulDiv(284, GetDpiForWindow(window), 96), MulDiv(300, GetDpiForWindow(window), 96)};
    AdjustWindowRectExForDpi(&size, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE,
                             WS_EX_DLGMODALFRAME, GetDpiForWindow(window));
    SetWindowPos(carWindow, nullptr, r.left + 80, r.top + 80,
                 size.right - size.left, size.bottom - size.top, SWP_NOZORDER);
    rescale(carWindow);
    layoutCars();
    fillCars(cars);
    EnableWindow(window, FALSE);
    SetFocus(GetDlgItem(carWindow, ID_CARID));
}

// ---- Main window -------------------------------------------------------------

void create() {
    const HINSTANCE app = GetModuleHandleW(nullptr);
    auto child = [&](const wchar_t* type, const wchar_t* text, DWORD style, int id) {
        return CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 0, 0,
                               window, reinterpret_cast<HMENU>(INT_PTR(id)), app, nullptr);
    };
    list = child(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER, ID_LIST);
    edit = child(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER, ID_EDIT);
    button = child(L"BUTTON", L"Apply", BS_DEFPUSHBUTTON, ID_APPLY);
    SendMessageW(edit, EM_SETLIMITTEXT, 0, 0);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    rescale(window);

    const wchar_t* names[] = {L"Name", L"Type", L"Value"};
    const int widths[] = {260, 70, 420};
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.cx = px(widths[i]);
        c.pszText = const_cast<wchar_t*>(names[i]);
        ListView_InsertColumn(list, i, &c);
    }
    show(-1);
    DragAcceptFiles(window, TRUE);
}

LRESULT CALLBACK proc(HWND h, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_CREATE:
        window = h;
        create();
        return 0;
    case WM_SIZE:
        layout();
        return 0;
    case WM_DPICHANGED: {
        const UINT old = dpi;
        moveTo(h, l);
        rescale(h);
        for (int i = 0; i < 3; ++i)   // keep any widths the user dragged
            ListView_SetColumnWidth(list, i, MulDiv(ListView_GetColumnWidth(list, i), dpi, old));
        layout();
        return 0;
    }
    case WM_NOTIFY: {
        const auto* n = reinterpret_cast<const NMLISTVIEW*>(l);
        if (n->hdr.idFrom == ID_LIST && n->hdr.code == LVN_ITEMCHANGED &&
            (n->uNewState & LVIS_SELECTED) && n->iItem != row) {
            apply();
            show(n->iItem);
        }
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_APPLY: apply(); break;
        case ID_OPEN: {
            std::filesystem::path path;
            if (discard() && pick(false, path)) load(path);
            break;
        }
        case ID_SAVE: save(false); break;
        case ID_SAVEAS: save(true); break;
        case ID_CARS: openCars(); break;
        case ID_EXIT: SendMessageW(h, WM_CLOSE, 0, 0); break;
        }
        return 0;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(w);
        wchar_t name[32768];
        const bool got = DragQueryFileW(drop, 0, name, 32768) != 0;
        DragFinish(drop);
        if (got && discard()) load(name);
        return 0;
    }
    case WM_CLOSE:
        if (discard()) DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, message, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE app, HINSTANCE, PWSTR, int showCommand) {
    const INITCOMMONCONTROLSEX controls{sizeof controls, ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&controls);

    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = app;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    c.lpszClassName = L"a8gui";
    RegisterClassW(&c);
    c.lpfnWndProc = carProc;
    c.lpszClassName = L"a8cars";
    RegisterClassW(&c);

    const HMENU menu = CreateMenu(), fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_STRING, ID_OPEN, L"&Open...\tCtrl+O");
    AppendMenuW(fileMenu, MF_STRING, ID_SAVE, L"&Save\tCtrl+S");
    AppendMenuW(fileMenu, MF_STRING, ID_SAVEAS, L"Save &As...");
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(fileMenu, MF_STRING, ID_EXIT, L"E&xit");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(fileMenu), L"&File");
    AppendMenuW(menu, MF_STRING, ID_CARS, L"&Owned cars");

    CreateWindowExW(0, L"a8gui", L"", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                    CW_USEDEFAULT, 0, nullptr, menu, app, nullptr);
    SetWindowPos(window, nullptr, 0, 0, px(820), px(600), SWP_NOMOVE | SWP_NOZORDER);
    title();
    ShowWindow(window, showCommand);

    int argc = 0;
    if (wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc > 1) load(argv[1]);
        LocalFree(argv);
    }

    ACCEL keys[] = {{FCONTROL | FVIRTKEY, 'O', ID_OPEN}, {FCONTROL | FVIRTKEY, 'S', ID_SAVE}};
    const HACCEL accelerators = CreateAcceleratorTableW(keys, 2);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
    {
        if (carWindow) {
            if (IsDialogMessageW(carWindow, &m)) continue;
        } else if (TranslateAcceleratorW(window, accelerators, &m) || IsDialogMessageW(window, &m)) {
            continue;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
