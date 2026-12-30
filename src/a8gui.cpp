// Win32 editor for Asphalt 8 saves and their decrypted text form.
#include "a8text.hpp"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#ifdef _MSC_VER
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' " \
    "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

namespace {

namespace txt = a8::text;

enum : int { ID_APPLY = IDOK, ID_OPEN = 100, ID_SAVE, ID_SAVEAS, ID_EXIT, ID_LIST, ID_EDIT };

HWND window, list, edit, button;
txt::Document doc;
std::filesystem::path file;
bool isText = false, dirty = false;
int row = -1;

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
    for (HWND h : {list, edit, button})
        SendMessageW(h, WM_SETFONT, WPARAM(GetStockObject(DEFAULT_GUI_FONT)), TRUE);

    const wchar_t* names[] = {L"Name", L"Type", L"Value"};
    const int widths[] = {260, 70, 420};
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.cx = widths[i];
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
    case WM_SIZE: {
        const int width = LOWORD(l), height = HIWORD(l);
        MoveWindow(list, 0, 0, width, height - 36, TRUE);
        MoveWindow(edit, 6, height - 30, width - 102, 24, TRUE);
        MoveWindow(button, width - 90, height - 30, 84, 24, TRUE);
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

    const HMENU menu = CreateMenu(), fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_STRING, ID_OPEN, L"&Open...\tCtrl+O");
    AppendMenuW(fileMenu, MF_STRING, ID_SAVE, L"&Save\tCtrl+S");
    AppendMenuW(fileMenu, MF_STRING, ID_SAVEAS, L"Save &As...");
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(fileMenu, MF_STRING, ID_EXIT, L"E&xit");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(fileMenu), L"&File");

    CreateWindowExW(0, c.lpszClassName, L"", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                    820, 600, nullptr, menu, app, nullptr);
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
        if (!TranslateAcceleratorW(window, accelerators, &m) && !IsDialogMessageW(window, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    return 0;
}
