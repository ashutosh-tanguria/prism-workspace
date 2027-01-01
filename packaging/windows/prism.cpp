// Small Windows host for PRISM. Use the OS codecs and the portable Rust worker.
#define NOMINMAX
#define UNICODE
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Foundation.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <memory>
namespace fs = std::filesystem;
using namespace winrt::Windows;
using namespace Gdiplus;
HWND frame, editor, list, back, next, status;
Storage::Streams::InMemoryRandomAccessStream buffer{nullptr};
winrt::com_ptr<IStream> stream;
std::unique_ptr<Image> picture;
Data::Pdf::PdfDocument pdf{nullptr};
unsigned page;
std::vector<fs::path> files;
void reset() {
    picture.reset();
    stream = nullptr;
    buffer = nullptr;
    pdf = nullptr;
    page = 0;
    ShowWindow(editor, SW_HIDE);
    ShowWindow(list, SW_HIDE);
    EnableWindow(back, FALSE);
    EnableWindow(next, FALSE);
    InvalidateRect(frame, nullptr, TRUE);
}
void render(unsigned n) {
    auto p = pdf.GetPage(n);
    Storage::Streams::InMemoryRandomAccessStream data;
    Data::Pdf::PdfPageRenderOptions opts;
    auto size = p.Size();
    opts.DestinationWidth(unsigned(1800 * size.Width / std::max(size.Width, size.Height)) + 1);
    p.RenderToStreamAsync(data, opts).get();
    p.Close();
    data.Seek(0);
    winrt::com_ptr<IStream> in;
    Storage::Streams::DataReader reader(data.GetInputStreamAt(0));
    auto length = uint32_t(data.Size());
    reader.LoadAsync(length).get();
    std::vector<uint8_t> bytes(length);
    reader.ReadBytes(bytes);
    in.attach(SHCreateMemStream(bytes.data(), length));
    if (!in)
        throw 1;
    auto img = std::make_unique<Image>(in.get());
    if (img->GetLastStatus() != Ok)
        throw 1;
    picture = std::move(img);
    stream = std::move(in);
    buffer = data;
    page = n;
    EnableWindow(back, n > 0);
    EnableWindow(next, n + 1 < pdf.PageCount());
    SetWindowText(
        status,
        (L"Page " + std::to_wstring(n + 1) + L" / " + std::to_wstring(pdf.PageCount())).c_str());
    InvalidateRect(frame, nullptr, TRUE);
}
void openFile(fs::path file) {
    reset();
    file = fs::absolute(file);
    auto ext = file.extension().wstring();
    CharLowerBuffW(ext.data(), DWORD(ext.size()));
    if (fs::file_size(file) > 128ull * 1024 * 1024)
        throw 1;
    if (ext == L".pdf") {
        pdf = Data::Pdf::PdfDocument::LoadFromFileAsync(
                  Storage::StorageFile::GetFileFromPathAsync(winrt::hstring(file.wstring())).get())
                  .get();
        render(0);
    } else if (ext == L".png" || ext == L".jpg" || ext == L".jpeg") {
        picture = std::make_unique<Image>(file.c_str());
        if (picture->GetLastStatus() != Ok)
            throw 1;
        SetWindowText(status, L"Image • fit");
    } else if (ext == L".txt" || ext == L".md" || ext == L".csv" || ext == L".json") {
        if (fs::file_size(file) > 2097152)
            throw 1;
        std::ifstream input(file, std::ios::binary);
        if (!input)
            throw 1;
        std::string bytes((std::istreambuf_iterator<char>(input)), {});
        if (bytes.find('\0') != std::string::npos)
            throw 1;
        std::wstring text;
        for (auto c : winrt::to_hstring(std::string_view(bytes))) {
            if (c == '\n' && (text.empty() || text.back() != '\r'))
                text += '\r';
            text += c;
        }
        SetWindowText(editor, text.c_str());
        ShowWindow(editor, SW_SHOW);
        SetFocus(editor);
        SetWindowText(status, L"Read only");
    } else
        throw 1;
    SetWindowText(frame, (L"PRISM  •  " + file.filename().wstring()).c_str());
    std::erase(files, file);
    files.push_back(file);
}
bool choose(wchar_t *name, bool save) {
    OPENFILENAME dialog{sizeof(dialog)};
    dialog.hwndOwner = frame;
    dialog.lpstrFile = name;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrFilter =
        save ? L"PDF\0*.pdf\0" : L"Reader files\0*.pdf;*.png;*.jpg;*.jpeg;*.txt;*.md;*.csv;*.json\0";
    dialog.lpstrDefExt = save ? L"pdf" : nullptr;
    dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? 0 : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileName(&dialog) : GetOpenFileName(&dialog);
}
void exportPDF() {
    if (!picture || pdf)
        return;
    wchar_t output[MAX_PATH] = {}, exe[MAX_PATH] = {};
    if (!choose(output, true))
        return;
    if (!GetModuleFileName(nullptr, exe, MAX_PATH) || fs::exists(output))
        throw 1;
    auto core = fs::path(exe).parent_path() / L"prism-core.exe";
    std::wstring cmd = L"prism-core convert images-pdf \"" + std::wstring(output) + L"\" \"" +
                       files.back().wstring() + L"\"";
    STARTUPINFO si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcess(core.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                       nullptr, &si, &pi))
        throw 1;
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (code)
        throw 1;
    openFile(output);
}
LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    try {
        if (m == WM_DESTROY) {
            PostQuitMessage(0);
            return 0;
        }
        if (m == WM_SIZE && editor) {
            for (auto child : {editor, list})
                MoveWindow(child, 166, 60, LOWORD(b) - 180, HIWORD(b) - 75, TRUE);
            return 0;
        }
        if (m == WM_COMMAND) {
            int id = LOWORD(a);
            if (id == 1 || id == 9) {
                wchar_t name[MAX_PATH] = {};
                if (choose(name, false))
                    openFile(name);
            }
            if (id == 2)
                exportPDF();
            if (id == 8) {
                reset();
                SendMessage(list, LB_RESETCONTENT, 0, 0);
                for (auto &f : files)
                    SendMessage(list, LB_ADDSTRING, 0, (LPARAM)f.c_str());
                ShowWindow(list, SW_SHOW);
                SetFocus(list);
                SetWindowText(status, L"Session files");
            }
            if (id == 13 && HIWORD(a) == LBN_DBLCLK)
                openFile(files.at(SendMessage(list, LB_GETCURSEL, 0, 0)));
            if (id == 11 && pdf && page)
                render(page - 1);
            if (id == 12 && pdf && page + 1 < pdf.PageCount())
                render(page + 1);
            EnableWindow(GetDlgItem(w, 2), picture && !pdf);
            return 0;
        }
        if (m == WM_PAINT) {
            PAINTSTRUCT ps;
            auto dc = BeginPaint(w, &ps);
            if (picture) {
                RECT r;
                GetClientRect(w, &r);
                int x = r.right - 180, y = r.bottom - 75;
                if (x > 0 && y > 0) {
                    Graphics g(dc);
                    double scale =
                        std::min(double(x) / picture->GetWidth(), double(y) / picture->GetHeight());
                    int width = int(scale * picture->GetWidth()),
                        height = int(scale * picture->GetHeight());
                    g.DrawImage(picture.get(), 166 + (x - width) / 2, 60 + (y - height) / 2, width,
                                height);
                }
            }
            EndPaint(w, &ps);
            return 0;
        }
    } catch (...) {
        reset();
        EnableWindow(GetDlgItem(w, 2), FALSE);
        SetWindowText(status, L"Operation failed");
        MessageBox(w, L"Check the file format, size and permissions. Export to a new path.", L"PRISM",
                   MB_OK | MB_ICONWARNING);
        return 0;
    }
    return DefWindowProc(w, m, a, b);
}
int WINAPI wWinMain(HINSTANCE h, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    winrt::init_apartment();
    GdiplusStartupInput startup;
    ULONG_PTR token;
    if (GdiplusStartup(&token, &startup, nullptr) != Ok)
        return 1;
    WNDCLASS wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = h;
    wc.lpszClassName = L"PrismPreview";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClass(&wc);
    frame = CreateWindow(wc.lpszClassName, L"PRISM • Windows developer preview",
                         WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1050, 690,
                         nullptr, nullptr, h, nullptr);
    if (!frame)
        return 2;
    auto control = [&](const wchar_t *type, const wchar_t *label, int id, int x, int y, int width,
                       DWORD flags) {
        auto c = CreateWindow(type, label, WS_CHILD | flags, x, y, width, 35, frame, (HMENU)(INT_PTR)id,
                              h, nullptr);
        SendMessage(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        return c;
    };
    int i = 0;
    for (auto label : {L"&Reader • Open", L"PDF Studio • Export", L"Docs", L"Slides", L"Sheets",
                       L"Creative Studio", L"Connect", L"&Spaces • Recent", L"&Files", L"Search"}) {
        ++i;
        auto c = control(L"BUTTON", label, i, 10, 15 + 43 * i, 145, WS_VISIBLE | WS_TABSTOP);
        EnableWindow(c, i == 1 || i == 8 || i == 9);
    }
    back = control(L"BUTTON", L"Previous", 11, 166, 12, 100, WS_VISIBLE | WS_TABSTOP);
    next = control(L"BUTTON", L"Next", 12, 274, 12, 100, WS_VISIBLE | WS_TABSTOP);
    status =
        control(L"STATIC", L"Open a PDF, PNG, JPEG or UTF-8 text file", 0, 390, 20, 430, WS_VISIBLE);
    editor = control(L"EDIT", L"", 14, 0, 0, 1, ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_TABSTOP);
    list = control(L"LISTBOX", L"", 13, 0, 0, 1, LBS_NOTIFY | WS_VSCROLL | WS_TABSTOP);
    reset();
    ShowWindow(frame, SW_SHOW);
    SendMessage(frame, WM_SIZE, 0, MAKELPARAM(1000, 630));
    int count;
    auto args = CommandLineToArgvW(GetCommandLine(), &count);
    bool test = count == 3 && std::wstring(args[1]) == L"--smoke";
    int result = 0;
    try {
        if (count > 1)
            openFile(args[test ? 2 : 1]);
        UpdateWindow(frame);
    } catch (...) {
        reset();
        result = 3;
        SetWindowText(status, L"Cannot open this file");
    }
    LocalFree(args);
    MSG msg;
    while (!test && GetMessage(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && pdf && (msg.wParam == VK_PRIOR || msg.wParam == VK_NEXT)) {
            SendMessage(frame, WM_COMMAND, msg.wParam == VK_PRIOR ? 11 : 12, 0);
            continue;
        }
        if (!IsDialogMessage(frame, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    reset();
    GdiplusShutdown(token);
    return result;
}
