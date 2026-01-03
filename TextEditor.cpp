// ------------------------------------------------------------
// textEditor.cpp
// v2.0
// ------------------------------------------------------------

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <set>
#include <algorithm>

#include "plugin2.h"

// ビジュアルスタイルを有効化
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// ==============================================================================
//  定数・ID定義
// ==============================================================================

// メインコントロールID
#define IDC_MAIN_INPUT   3000   // テキスト入力欄
#define IDC_EDIT_BTN     3001   // 編集/完了ボタン
#define IDC_APPLY_BTN    3002   // 反映ボタン
#define IDC_RESET_BTN    3003   // 初期化ボタン
#define IDC_CONFIG_BTN   3004   // 設定ボタン

// 設定ダイアログ用ID
#define IDC_CFG_SIZE       5001
#define IDC_CFG_FONT       5002
#define IDC_CFG_BOLD       5005
#define IDC_CFG_ITALIC     5006
#define IDC_CFG_COLOR_BTN  5007
#define IDC_CFG_COLOR_CODE 5008
#define IDC_CFG_OK         5003
#define IDC_CFG_CANCEL     5004

// 動的生成行のIDベース
#define ROW_ID_BASE      4000 
#define ID_OFFSET_SLIDER 1
#define ID_OFFSET_COMBO  2
#define ID_OFFSET_BOLD   3
#define ID_OFFSET_ITALIC 4
#define ID_OFFSET_VAL    5
#define ID_OFFSET_COLOR  6
#define ID_OFFSET_CODE   7 

// レイアウト定数
#define HEADER_HEIGHT     50
#define FOOTER_HEIGHT     100
#define ROW_HEIGHT_SINGLE 35
#define ROW_HEIGHT_DOUBLE 70
#define BREAK_WIDTH       500   

// デザインカラー定義
#define COL_BG          RGB(52, 52, 52)   
#define COL_BTN_BG      RGB(96, 96, 96)
#define COL_BTN_PUSH    RGB(70, 70, 70)
#define COL_EDIT_BG     RGB(40, 40, 40)   
#define COL_TEXT        RGB(255, 255, 255)

// ==============================================================================
//  構造体・グローバル変数
// ==============================================================================

// 1文字ごとの編集UIを管理する構造体
struct CharRow {
    wchar_t character;
    HWND hLabel;      // 文字表示
    HWND hSlider;     // サイズ変更
    HWND hValInput;   // 数値入力
    HWND hCombo;      // フォント選択
    HWND hBold;       // 太字
    HWND hItalic;     // 斜体
    HWND hColorBtn;   // 色選択
    HWND hColorCode;  // カラーコード
    COLORREF color;   // 現在の色
};

// ウィンドウごとの状態保持用（ドッキング/ポップアップ共用）
struct EditorState {
    std::vector<CharRow> rows;
    bool isEditingText = false; 
    
    // スクロール・ドラッグ操作用
    bool isDragging = false;
    int dragAnchor = 0;
    int scrollY = 0;
    int totalContentHeight = 0;
    
    // 初期化用データ
    std::wstring rawText; 
    bool isPopup = false;       
};

// グローバル
Au::EDIT_HANDLE* g_my_edit_handle = nullptr;
WNDPROC g_defEditProc = nullptr;
HFONT hGuiFont = nullptr;
std::vector<std::wstring> g_fontList;
static COLORREF g_customColors[16] = { 0 };

// 共有リソース（ブラシ）
HBRUSH g_hBrBg = nullptr;
HBRUSH g_hBrBtn = nullptr;
HBRUSH g_hBrBtnPush = nullptr; 
HBRUSH g_hBrEdit = nullptr;

// デフォルト設定値
int g_defSize = 50;
wchar_t g_defFont[64] = L"メイリオ";
bool g_defBold = false;
bool g_defItalic = false;
COLORREF g_defColor = RGB(255, 255, 255);

// ドッキングウィンドウ用の静的ステート
static EditorState g_dockedState;

// プロトタイプ宣言
LRESULT CALLBACK MyEditProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
void UpdateLayout(HWND hwnd, EditorState* state);

// ==============================================================================
//  ユーティリティ関数
// ==============================================================================

// テーマ無効化 (フラットデザイン適用)
typedef HRESULT (WINAPI *PSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);
void DisableTheme(HWND hwnd) {
    HMODULE hUxTheme = LoadLibraryW(L"uxtheme.dll");
    if (hUxTheme) {
        PSetWindowTheme pSetWindowTheme = (PSetWindowTheme)GetProcAddress(hUxTheme, "SetWindowTheme");
        if (pSetWindowTheme) pSetWindowTheme(hwnd, L"", L"");
        FreeLibrary(hUxTheme);
    }
}

// 文字列変換 (UTF-8 <-> Wide)
std::wstring Utf8ToWide(const char* src) {
    if (!src || src[0] == '\0') return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (size <= 0) return L"";
    std::vector<wchar_t> buf(size);
    MultiByteToWideChar(CP_UTF8, 0, src, -1, buf.data(), size);
    return std::wstring(buf.data());
}

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

// エイリアスデータからテキスト部分を抽出
std::string ExtractTextFromAlias(const char* alias) {
    if (!alias) return "";
    std::string data = alias;
    std::string key = "テキスト=";
    size_t pos = data.find("\n" + key);
    if (pos == std::string::npos) { if (data.find(key) == 0) pos = 0; else return ""; } 
    else { pos += 1; }
    pos += key.length();
    size_t endPos = data.find_first_of("\r\n", pos);
    if (endPos == std::string::npos) endPos = data.length();
    return data.substr(pos, endPos - pos);
}

// 色変換
void ColorToHexStr(COLORREF color, wchar_t* buf, size_t size) {
    swprintf_s(buf, size, L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
}

COLORREF HexStrToColor(const std::wstring& hex) {
    std::wstring s = hex;
    if (s.empty()) return -1;
    if (s[0] == L'#') s = s.substr(1);
    if (s.length() != 6) return -1;
    wchar_t* end;
    unsigned long val = wcstoul(s.c_str(), &end, 16);
    if (*end != 0) return -1;
    return RGB((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
}

// ==============================================================================
//  設定ファイル (INI) 操作
// ==============================================================================
void GetIniPath(wchar_t* buf, int size) {
    GetCurrentDirectoryW(size, buf);
    wcscat_s(buf, size, L"\\TextEditor.ini");
}
void LoadConfig() {
    wchar_t path[MAX_PATH]; GetIniPath(path, MAX_PATH);
    g_defSize = GetPrivateProfileIntW(L"Config", L"DefaultSize", 50, path);
    GetPrivateProfileStringW(L"Config", L"DefaultFont", L"メイリオ", g_defFont, 64, path);
    g_defBold = GetPrivateProfileIntW(L"Config", L"DefaultBold", 0, path) != 0;
    g_defItalic = GetPrivateProfileIntW(L"Config", L"DefaultItalic", 0, path) != 0;
    g_defColor = (COLORREF)GetPrivateProfileIntW(L"Config", L"DefaultColor", RGB(255,255,255), path);
}
void SaveConfig() {
    wchar_t path[MAX_PATH]; GetIniPath(path, MAX_PATH);
    wchar_t buf[32];
    swprintf_s(buf, 32, L"%d", g_defSize); WritePrivateProfileStringW(L"Config", L"DefaultSize", buf, path);
    WritePrivateProfileStringW(L"Config", L"DefaultFont", g_defFont, path);
    swprintf_s(buf, 32, L"%d", g_defBold ? 1 : 0); WritePrivateProfileStringW(L"Config", L"DefaultBold", buf, path);
    swprintf_s(buf, 32, L"%d", g_defItalic ? 1 : 0); WritePrivateProfileStringW(L"Config", L"DefaultItalic", buf, path);
    swprintf_s(buf, 32, L"%u", g_defColor); WritePrivateProfileStringW(L"Config", L"DefaultColor", buf, path);
}

// ==============================================================================
//  フォント列挙
// ==============================================================================
int CALLBACK EnumFontFamExProc(ENUMLOGFONTEXW* lpelfe, NEWTEXTMETRICEXW* lpntme, DWORD FontType, LPARAM lParam) {
    std::set<std::wstring>* pFonts = (std::set<std::wstring>*)lParam;
    if (lpelfe->elfLogFont.lfFaceName[0] != L'@') pFonts->insert(lpelfe->elfLogFont.lfFaceName);
    return 1;
}
void LoadSystemFonts(HWND hwnd) {
    if (!g_fontList.empty()) return;
    HDC hdc = GetDC(hwnd);
    LOGFONTW lf = { 0 }; lf.lfCharSet = DEFAULT_CHARSET;
    std::set<std::wstring> fontSet;
    EnumFontFamiliesExW(hdc, &lf, (FONTENUMPROCW)EnumFontFamExProc, (LPARAM)&fontSet, 0);
    ReleaseDC(hwnd, hdc);
    g_fontList.assign(fontSet.begin(), fontSet.end());
}

// ==============================================================================
//  メインロジック (行生成・解析)
// ==============================================================================

// 行のUI破棄
void ClearRows(EditorState* state) {
    for (auto& row : state->rows) {
        DestroyWindow(row.hLabel); DestroyWindow(row.hSlider); DestroyWindow(row.hValInput);
        DestroyWindow(row.hCombo); DestroyWindow(row.hBold); DestroyWindow(row.hItalic);
        DestroyWindow(row.hColorBtn); DestroyWindow(row.hColorCode);
    }
    state->rows.clear();
    state->scrollY = 0;
}

// テキストを解析して編集行を生成
void CreateRows(HWND hwnd, EditorState* state) {
    ClearRows(state);
    
    // テキスト取得 (初期値があればそれを使う)
    std::wstring text;
    if (!state->rawText.empty() && state->rows.empty()) {
        text = state->rawText; 
    } else {
        wchar_t buf[4096]; 
        GetDlgItemTextW(hwnd, IDC_MAIN_INPUT, buf, 4096);
        text = buf;
    }

    // 現在のスタイル (初期値はデフォルト)
    int currentSize = g_defSize;
    std::wstring currentFont = g_defFont;
    bool currentBold = g_defBold;
    bool currentItalic = g_defItalic;
    COLORREF currentColor = g_defColor;

    int id = ROW_ID_BASE;

    for (size_t i = 0; i < text.length(); i++) {
        // --- タグ解析 ---
        if (text[i] == L'<') {
            size_t end = text.find(L'>', i);
            if (end != std::wstring::npos) {
                std::wstring tag = text.substr(i + 1, end - i - 1);
                i = end; 

                if (tag.empty()) continue;

                // サイズ・フォント・装飾タグ <sSize,Font,Style>
                if (tag[0] == L's') { 
                    size_t p1 = tag.find(L',');
                    size_t p2 = (p1 != std::wstring::npos) ? tag.find(L',', p1 + 1) : std::wstring::npos;
                    
                    std::wstring sSize = (p1 != std::wstring::npos) ? tag.substr(1, p1 - 1) : tag.substr(1);
                    if (!sSize.empty()) currentSize = _wtoi(sSize.c_str());

                    if (p1 != std::wstring::npos) {
                        std::wstring sFont = (p2 != std::wstring::npos) ? tag.substr(p1 + 1, p2 - p1 - 1) : tag.substr(p1 + 1);
                        if (!sFont.empty()) currentFont = sFont;
                    }

                    currentBold = false; currentItalic = false;
                    if (p2 != std::wstring::npos) {
                        std::wstring sStyle = tag.substr(p2 + 1);
                        if (sStyle.find(L'B') != std::wstring::npos) currentBold = true;
                        if (sStyle.find(L'I') != std::wstring::npos) currentItalic = true;
                    }
                }
                // 色タグ <#RRGGBB>
                else if (tag[0] == L'#') { 
                    COLORREF c = HexStrToColor(tag);
                    if (c != -1) currentColor = c;
                }
                continue; 
            }
        }

        // --- 文字ごとのUI生成 ---
        CharRow row; 
        row.character = text[i]; 
        row.color = currentColor; 
        
        wchar_t s[2] = { row.character, 0 };
        
        row.hLabel = CreateWindowW(L"STATIC", s, WS_VISIBLE|WS_CHILD|SS_CENTER, 0,0,0,0, hwnd, NULL, GetModuleHandle(NULL), NULL);
        SendMessage(row.hLabel, WM_SETFONT, (WPARAM)hGuiFont, TRUE);

        row.hSlider = CreateWindowW(TRACKBAR_CLASSW, NULL, WS_VISIBLE|WS_CHILD|TBS_AUTOTICKS|TBS_NOTICKS, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_SLIDER), GetModuleHandle(NULL), NULL);
        SendMessage(row.hSlider, TBM_SETRANGE, TRUE, MAKELPARAM(1, 400)); 
        SendMessage(row.hSlider, TBM_SETPOS, TRUE, currentSize);

        wchar_t sizeStr[16]; swprintf_s(sizeStr, 16, L"%d", currentSize);
        row.hValInput = CreateWindowExW(0, L"EDIT", sizeStr, WS_VISIBLE|WS_CHILD|WS_BORDER|ES_NUMBER|ES_CENTER, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_VAL), GetModuleHandle(NULL), NULL);
        SendMessage(row.hValInput, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        SetWindowLongPtr(row.hValInput, GWLP_WNDPROC, (LONG_PTR)MyEditProc);

        row.hCombo = CreateWindowW(L"COMBOBOX", NULL, WS_VISIBLE|WS_CHILD|CBS_DROPDOWNLIST|WS_VSCROLL, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_COMBO), GetModuleHandle(NULL), NULL);
        SendMessage(row.hCombo, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        for(auto& f : g_fontList) SendMessageW(row.hCombo, CB_ADDSTRING, 0, (LPARAM)f.c_str());
        
        int defIdx = SendMessageW(row.hCombo, CB_FINDSTRINGEXACT, -1, (LPARAM)currentFont.c_str());
        if (defIdx == CB_ERR) defIdx = SendMessageW(row.hCombo, CB_FINDSTRINGEXACT, -1, (LPARAM)L"メイリオ");
        if (defIdx == CB_ERR) defIdx = 0;
        SendMessage(row.hCombo, CB_SETCURSEL, defIdx, 0);

        row.hBold = CreateWindowW(L"BUTTON", L"B", WS_VISIBLE|WS_CHILD|BS_PUSHLIKE|BS_AUTOCHECKBOX, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_BOLD), GetModuleHandle(NULL), NULL);
        SendMessage(row.hBold, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        DisableTheme(row.hBold);
        if (currentBold) SendMessage(row.hBold, BM_SETCHECK, BST_CHECKED, 0);

        row.hItalic = CreateWindowW(L"BUTTON", L"I", WS_VISIBLE|WS_CHILD|BS_PUSHLIKE|BS_AUTOCHECKBOX, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_ITALIC), GetModuleHandle(NULL), NULL);
        SendMessage(row.hItalic, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        DisableTheme(row.hItalic);
        if (currentItalic) SendMessage(row.hItalic, BM_SETCHECK, BST_CHECKED, 0);

        row.hColorBtn = CreateWindowW(L"BUTTON", L"色", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_COLOR), GetModuleHandle(NULL), NULL);
        SendMessage(row.hColorBtn, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        
        wchar_t colStr[10]; ColorToHexStr(row.color, colStr, 10);
        row.hColorCode = CreateWindowExW(0, L"EDIT", colStr, WS_VISIBLE|WS_CHILD|WS_BORDER|ES_CENTER, 0,0,0,0, hwnd, (HMENU)(INT_PTR)(id+ID_OFFSET_CODE), GetModuleHandle(NULL), NULL);
        SendMessage(row.hColorCode, WM_SETFONT, (WPARAM)hGuiFont, TRUE);
        SetWindowLongPtr(row.hColorCode, GWLP_WNDPROC, (LONG_PTR)MyEditProc);

        state->rows.push_back(row);
        id += 10;
    }
    UpdateLayout(hwnd, state);
}

// レイアウト更新 (リサイズ対応)
void UpdateLayout(HWND hwnd, EditorState* state) {
    RECT rc; GetClientRect(hwnd, &rc);
    int clientW = rc.right - rc.left;
    int clientH = rc.bottom - rc.top;

    bool isDoubleLine = (clientW < BREAK_WIDTH);
    int rowH = isDoubleLine ? ROW_HEIGHT_DOUBLE : ROW_HEIGHT_SINGLE;
    state->totalContentHeight = HEADER_HEIGHT + (state->rows.size() * rowH) + FOOTER_HEIGHT;

    int maxScroll = state->totalContentHeight - clientH;
    if (maxScroll < 0) maxScroll = 0;
    if (state->scrollY > maxScroll) state->scrollY = maxScroll;

    SCROLLINFO si = { sizeof(SCROLLINFO), SIF_ALL, 0, state->totalContentHeight, (UINT)clientH, state->scrollY, 0 };
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);

    SetWindowPos(GetDlgItem(hwnd, IDC_MAIN_INPUT), HWND_TOP, 10, 10, clientW - 100, 30, SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(hwnd, IDC_EDIT_BTN),   HWND_TOP, clientW - 85, 10, 75, 30, SWP_NOACTIVATE);

    int startY = HEADER_HEIGHT - state->scrollY;

    for (size_t i = 0; i < state->rows.size(); i++) {
        int y = startY + (i * rowH);
        if (y + rowH < 0 || y > clientH) continue;
        if (y < HEADER_HEIGHT) y = -10000; 

        CharRow& r = state->rows[i];
        if (isDoubleLine) {
            SetWindowPos(r.hLabel, NULL, 5, y + 5, 20, 20, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hSlider, NULL, 30, y, clientW - 90, 30, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hValInput, NULL, clientW - 55, y, 40, 24, SWP_NOZORDER | SWP_NOACTIVATE);
            int y2 = y + 35;
            int comboW = clientW - 200; if (comboW < 80) comboW = 80;
            SetWindowPos(r.hCombo, NULL, 30, y2, comboW, 300, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hBold, NULL, 30+comboW+5, y2, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hItalic, NULL, 30+comboW+40, y2, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hColorBtn, NULL, 30+comboW+75, y2, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hColorCode, NULL, 30+comboW+110, y2, 70, 24, SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            SetWindowPos(r.hLabel, NULL, 5, y + 5, 20, 20, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hSlider, NULL, 30, y, 100, 30, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hValInput, NULL, 135, y, 40, 24, SWP_NOZORDER | SWP_NOACTIVATE);
            int rightX = clientW - 190;
            int comboW = rightX - 180 - 10; if(comboW < 100) comboW = 100;
            SetWindowPos(r.hCombo, NULL, 180, y, comboW, 300, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hBold, NULL, rightX, y, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hItalic, NULL, rightX+35, y, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hColorBtn, NULL, rightX+70, y, 30, 25, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(r.hColorCode, NULL, rightX+105, y, 70, 24, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    int btnY = startY + (state->rows.size() * rowH) + 10;
    int btnW = (clientW - 30) / 3;
    SetWindowPos(GetDlgItem(hwnd, IDC_APPLY_BTN), NULL, 10, btnY, clientW - 20, 35, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(hwnd, IDC_RESET_BTN), NULL, 10, btnY + 40, btnW, 30, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(hwnd, IDC_CONFIG_BTN), NULL, 10 + btnW + 10, btnY + 40, btnW * 2, 30, SWP_NOZORDER | SWP_NOACTIVATE);
}

// 数値入力欄のサブクラス (ドラッグ操作対応)
LRESULT CALLBACK MyEditProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    HWND hParent = GetParent(hwnd);
    EditorState* state = (EditorState*)GetWindowLongPtr(hParent, GWLP_USERDATA);
    
    switch (message) {
    case WM_LBUTTONDOWN:
        if (state) {
            if (GetFocus() != hwnd) SetFocus(hwnd);
            SetCapture(hwnd); state->isDragging = true;
            int x = GET_X_LPARAM(lparam); int y = GET_Y_LPARAM(lparam);
            DWORD res = (DWORD)SendMessageW(hwnd, EM_CHARFROMPOS, 0, MAKELONG(x, y));
            int idx = LOWORD(res); state->dragAnchor = idx;
            SendMessageW(hwnd, EM_SETSEL, idx, idx); SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (state && state->isDragging) {
            int x = GET_X_LPARAM(lparam); int y = GET_Y_LPARAM(lparam);
            DWORD res = (DWORD)SendMessageW(hwnd, EM_CHARFROMPOS, 0, MAKELONG(x, y));
            int idx = LOWORD(res);
            SendMessageW(hwnd, EM_SETSEL, state->dragAnchor, idx); SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
            return 0;
        }
        break;
    case WM_LBUTTONUP: if (state && state->isDragging) { ReleaseCapture(); state->isDragging = false; return 0; } break;
    case WM_LBUTTONDBLCLK: if (GetFocus() != hwnd) SetFocus(hwnd); SendMessageW(hwnd, EM_SETSEL, 0, -1); return 0;
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS;
    }
    return CallWindowProc(g_defEditProc, hwnd, message, wparam, lparam);
}

// ==============================================================================
//  AviUtlへの反映処理
// ==============================================================================

// ドッキング/ポップアップ共通のコールバック
void HandleApplyCallback(void* param, Au::EDIT_SECTION* edit) {
    std::wstring* pText = (std::wstring*)param;
    if (!pText) return;
    std::string utf8 = WideToUtf8(*pText);
    
    Au::OBJECT_HANDLE obj = edit->get_focus_object();
    if (obj) edit->set_object_item_value(obj, L"テキスト", L"テキスト", utf8.c_str());
}

// ==============================================================================
//  設定ダイアログプロシージャ
// ==============================================================================
INT_PTR CALLBACK ConfigDlgProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_INITDIALOG:
        {
            HFONT font = CreateFontW(16,0,0,0,FW_NORMAL,0,0,0,SHIFTJIS_CHARSET,0,0,0,0,L"Yu Gothic UI");
            CreateWindowW(L"STATIC", L"デフォルトサイズ:", WS_VISIBLE|WS_CHILD|SS_LEFT, 10, 10, 120, 20, hwnd, NULL, GetModuleHandle(NULL), NULL);
            HWND hSize = CreateWindowExW(0, L"EDIT", L"", WS_VISIBLE|WS_CHILD|WS_BORDER|ES_NUMBER, 140, 10, 60, 20, hwnd, (HMENU)IDC_CFG_SIZE, GetModuleHandle(NULL), NULL);
            SetWindowLongPtr(hSize, GWLP_WNDPROC, (LONG_PTR)MyEditProc); 

            CreateWindowW(L"STATIC", L"デフォルトフォント:", WS_VISIBLE|WS_CHILD|SS_LEFT, 10, 40, 120, 20, hwnd, NULL, GetModuleHandle(NULL), NULL);
            CreateWindowW(L"COMBOBOX", L"", WS_VISIBLE|WS_CHILD|CBS_DROPDOWNLIST|WS_VSCROLL, 140, 40, 120, 200, hwnd, (HMENU)IDC_CFG_FONT, GetModuleHandle(NULL), NULL);
            CreateWindowW(L"STATIC", L"デフォルト装飾:", WS_VISIBLE|WS_CHILD|SS_LEFT, 10, 70, 120, 20, hwnd, NULL, GetModuleHandle(NULL), NULL);
            HWND hBold = CreateWindowW(L"BUTTON", L"太字(B)", WS_VISIBLE|WS_CHILD|BS_AUTOCHECKBOX, 140, 70, 60, 20, hwnd, (HMENU)IDC_CFG_BOLD, GetModuleHandle(NULL), NULL);
            DisableTheme(hBold);
            HWND hItalic = CreateWindowW(L"BUTTON", L"斜体(I)", WS_VISIBLE|WS_CHILD|BS_AUTOCHECKBOX, 210, 70, 60, 20, hwnd, (HMENU)IDC_CFG_ITALIC, GetModuleHandle(NULL), NULL);
            DisableTheme(hItalic);
            CreateWindowW(L"STATIC", L"デフォルト色:", WS_VISIBLE|WS_CHILD|SS_LEFT, 10, 100, 120, 20, hwnd, NULL, GetModuleHandle(NULL), NULL);
            CreateWindowW(L"BUTTON", L"色選択", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 140, 100, 60, 20, hwnd, (HMENU)IDC_CFG_COLOR_BTN, GetModuleHandle(NULL), NULL);
            HWND hCode = CreateWindowExW(0, L"EDIT", L"", WS_VISIBLE|WS_CHILD|WS_BORDER|ES_CENTER|ES_READONLY, 210, 100, 70, 20, hwnd, (HMENU)IDC_CFG_COLOR_CODE, GetModuleHandle(NULL), NULL);
            
            CreateWindowW(L"BUTTON", L"保存", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 60, 140, 80, 25, hwnd, (HMENU)IDC_CFG_OK, GetModuleHandle(NULL), NULL);
            CreateWindowW(L"BUTTON", L"キャンセル", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 160, 140, 80, 25, hwnd, (HMENU)IDC_CFG_CANCEL, GetModuleHandle(NULL), NULL);

            EnumChildWindows(hwnd, [](HWND hChild, LPARAM lp){ SendMessage(hChild, WM_SETFONT, lp, 0); return TRUE; }, (LPARAM)font);

            SetDlgItemInt(hwnd, IDC_CFG_SIZE, g_defSize, FALSE);
            for (const auto& f : g_fontList) SendDlgItemMessageW(hwnd, IDC_CFG_FONT, CB_ADDSTRING, 0, (LPARAM)f.c_str());
            SendDlgItemMessageW(hwnd, IDC_CFG_FONT, CB_SELECTSTRING, -1, (LPARAM)g_defFont);
            if (g_defBold) CheckDlgButton(hwnd, IDC_CFG_BOLD, BST_CHECKED);
            if (g_defItalic) CheckDlgButton(hwnd, IDC_CFG_ITALIC, BST_CHECKED);
            wchar_t hex[10]; ColorToHexStr(g_defColor, hex, 10);
            SetWindowTextW(hCode, hex);
        }
        return TRUE;
    case WM_CTLCOLORDLG: return (INT_PTR)g_hBrBg;
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)wparam, COL_TEXT); SetBkMode((HDC)wparam, TRANSPARENT); return (INT_PTR)g_hBrBg;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)wparam, COL_TEXT); SetBkColor((HDC)wparam, COL_EDIT_BG); return (INT_PTR)g_hBrEdit;
    case WM_CTLCOLORLISTBOX: SetTextColor((HDC)wparam, COL_TEXT); SetBkColor((HDC)wparam, COL_EDIT_BG); return (INT_PTR)g_hBrEdit;
    case WM_CTLCOLORBTN: SetTextColor((HDC)wparam, COL_TEXT); SetBkMode((HDC)wparam, TRANSPARENT); return (INT_PTR)g_hBrBg;
    case WM_DRAWITEM:
    {
        LPDRAWITEMSTRUCT p = (LPDRAWITEMSTRUCT)lparam;
        if (p->CtlType == ODT_BUTTON) {
            HBRUSH h = (p->itemState & ODS_SELECTED) ? g_hBrBtnPush : g_hBrBtn;
            FillRect(p->hDC, &p->rcItem, h);
            SetTextColor(p->hDC, COL_TEXT); SetBkMode(p->hDC, TRANSPARENT);
            WCHAR t[32]; GetWindowTextW(p->hwndItem, t, 32);
            DrawTextW(p->hDC, t, -1, &p->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        return FALSE;
    }
    case WM_COMMAND:
        int id = LOWORD(wparam);
        if (id == IDC_CFG_COLOR_BTN) { 
            CHOOSECOLORW cc = { sizeof(cc), hwnd, 0, g_defColor, g_customColors, CC_FULLOPEN|CC_RGBINIT };
            if (ChooseColorW(&cc)) {
                wchar_t hex[10]; ColorToHexStr(cc.rgbResult, hex, 10);
                SetWindowTextW(GetDlgItem(hwnd, IDC_CFG_COLOR_CODE), hex);
            }
        }
        else if (id == IDC_CFG_OK) {
            g_defSize = GetDlgItemInt(hwnd, IDC_CFG_SIZE, NULL, FALSE);
            GetDlgItemTextW(hwnd, IDC_CFG_FONT, g_defFont, 64);
            g_defBold = IsDlgButtonChecked(hwnd, IDC_CFG_BOLD) == BST_CHECKED;
            g_defItalic = IsDlgButtonChecked(hwnd, IDC_CFG_ITALIC) == BST_CHECKED;
            wchar_t hex[10]; GetWindowTextW(GetDlgItem(hwnd, IDC_CFG_COLOR_CODE), hex, 10);
            COLORREF c = HexStrToColor(hex); if(c != -1) g_defColor = c;
            SaveConfig(); EndDialog(hwnd, IDOK);
        }
        else if (id == IDC_CFG_CANCEL) EndDialog(hwnd, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

// ==============================================================================
//  ダイアログ構築クラス (バイナリテンプレート生成)
// ==============================================================================
class DialogBuilder {
    std::vector<unsigned char> data;
public:
    void AlignToDword() { while (data.size() % 4 != 0) data.push_back(0); }
    void AddData(const void* src, size_t size) { const unsigned char* p = (const unsigned char*)src; data.insert(data.end(), p, p + size); }
    void AddWord(WORD w) { AddData(&w, sizeof(WORD)); }
    void AddDword(DWORD d) { AddData(&d, sizeof(DWORD)); }
    void AddString(LPCWSTR str) { if (!str) AddWord(0); else AddData(str, (wcslen(str) + 1) * sizeof(WCHAR)); }
    void Begin(LPCWSTR title, int x, int y, int w, int h, DWORD style = 0) {
        AlignToDword();
        if (style == 0) style = WS_POPUP | WS_VISIBLE | DS_SETFONT | WS_CLIPCHILDREN; 
        DWORD exStyle = WS_EX_CONTROLPARENT;
        AddDword(style); AddDword(exStyle); AddWord(0); AddWord(x); AddWord(y); AddWord(w); AddWord(h);
        AddWord(0); AddWord(0); AddString(title); AddWord(9); AddString(L"Yu Gothic UI"); 
    }
    void AddControl(LPCWSTR className, LPCWSTR text, WORD id, int x, int y, int w, int h, DWORD style) {
        AlignToDword();
        if (wcscmp(className, L"BUTTON") == 0 && (style & BS_AUTOCHECKBOX) == 0 && (style & BS_CHECKBOX) == 0) style |= BS_OWNERDRAW; 
        AddDword(style | WS_CHILD | WS_VISIBLE);
        AddDword(0); AddWord(x); AddWord(y); AddWord(w); AddWord(h); AddWord(id);
        if (wcscmp(className, L"BUTTON") == 0) { AddWord(0xFFFF); AddWord(0x0080); }
        else if (wcscmp(className, L"EDIT") == 0) { AddWord(0xFFFF); AddWord(0x0081); }
        else if (wcscmp(className, L"STATIC") == 0) { AddWord(0xFFFF); AddWord(0x0082); }
        else if (wcscmp(className, L"COMBOBOX") == 0) { AddWord(0xFFFF); AddWord(0x0085); }
        else { AddString(className); }
        AddString(text); AddWord(0);
    }
    DLGTEMPLATE* GetTemplate() { return (DLGTEMPLATE*)data.data(); }
};

// ==============================================================================
//  メインダイアログプロシージャ
// ==============================================================================
INT_PTR CALLBACK DlgProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    EditorState* state = (EditorState*)GetWindowLongPtr(hwnd, GWLP_USERDATA);

    switch (message) {
    case WM_INITDIALOG:
    {
        state = (EditorState*)lparam;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)state);

        LoadConfig();
        LoadSystemFonts(hwnd);
        hGuiFont = CreateFontW(16,0,0,0,FW_NORMAL,0,0,0,SHIFTJIS_CHARSET,0,0,0,0,L"Yu Gothic UI");
        
        HWND hIn = CreateWindowExW(0, L"EDIT", L"Sample", WS_VISIBLE|WS_CHILD|ES_AUTOHSCROLL|ES_READONLY, 0,0,0,0, hwnd, (HMENU)IDC_MAIN_INPUT, GetModuleHandle(NULL), NULL);
        g_defEditProc = (WNDPROC)SetWindowLongPtr(hIn, GWLP_WNDPROC, (LONG_PTR)MyEditProc);

        CreateWindowW(L"BUTTON", L"編集", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 0,0,0,0, hwnd, (HMENU)IDC_EDIT_BTN, GetModuleHandle(NULL), NULL);
        CreateWindowW(L"BUTTON", L"反映", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 0,0,0,0, hwnd, (HMENU)IDC_APPLY_BTN, GetModuleHandle(NULL), NULL);
        CreateWindowW(L"BUTTON", L"初期化", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 0,0,0,0, hwnd, (HMENU)IDC_RESET_BTN, GetModuleHandle(NULL), NULL);
        CreateWindowW(L"BUTTON", L"デフォルト設定", WS_VISIBLE|WS_CHILD|BS_PUSHBUTTON|BS_OWNERDRAW, 0,0,0,0, hwnd, (HMENU)IDC_CONFIG_BTN, GetModuleHandle(NULL), NULL);
        
        SendDlgItemMessage(hwnd, IDC_MAIN_INPUT, WM_SETFONT, (WPARAM)hGuiFont, 0);
        SendDlgItemMessage(hwnd, IDC_EDIT_BTN, WM_SETFONT, (WPARAM)hGuiFont, 0);
        SendDlgItemMessage(hwnd, IDC_APPLY_BTN, WM_SETFONT, (WPARAM)hGuiFont, 0);
        SendDlgItemMessage(hwnd, IDC_RESET_BTN, WM_SETFONT, (WPARAM)hGuiFont, 0);
        SendDlgItemMessage(hwnd, IDC_CONFIG_BTN, WM_SETFONT, (WPARAM)hGuiFont, 0);

        if (state && !state->rawText.empty()) {
            SetWindowTextW(hIn, state->rawText.c_str());
            SetWindowTextW(GetDlgItem(hwnd, IDC_EDIT_BTN), L"編集");
            SendMessage(hIn, EM_SETREADONLY, TRUE, 0);
            state->isEditingText = false; 
            CreateRows(hwnd, state); 
        } else {
            if (state) SetWindowTextW(hIn, L"");
            SetWindowTextW(GetDlgItem(hwnd, IDC_EDIT_BTN), L"完了");
            SendMessage(hIn, EM_SETREADONLY, FALSE, 0);
            if(state) state->isEditingText = true;
            ClearRows(state);
            SetFocus(hIn);
        }
        return TRUE;
    }

    case WM_DESTROY:
        // モードレスのため手動でメモリ解放
        if (state && state->isPopup) {
            delete state;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
        }
        return TRUE;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return TRUE;

    case WM_NCHITTEST:
    {
        POINT pt = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
        ScreenToClient(hwnd, &pt);
        RECT rc; GetClientRect(hwnd, &rc);
        if (pt.x >= rc.right - 10 && pt.y >= rc.bottom - 10) return HTBOTTOMRIGHT; 
        if (pt.x >= rc.right - 5) return HTRIGHT; 
        if (pt.y >= rc.bottom - 5) return HTBOTTOM; 
        if (pt.y < 30) return HTCAPTION; 
        return HTCLIENT;
    }

    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wparam; RECT rc; GetClientRect(hwnd, &rc); FillRect(hdc, &rc, g_hBrBg); return TRUE;
    }
    case WM_CTLCOLORDLG: return (INT_PTR)g_hBrBg;
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)wparam, COL_TEXT); SetBkMode((HDC)wparam, TRANSPARENT); return (INT_PTR)g_hBrBg;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)wparam, COL_TEXT); SetBkColor((HDC)wparam, COL_EDIT_BG); return (INT_PTR)g_hBrEdit;
    case WM_CTLCOLORLISTBOX: SetTextColor((HDC)wparam, COL_TEXT); SetBkColor((HDC)wparam, COL_EDIT_BG); return (INT_PTR)g_hBrEdit;
    case WM_CTLCOLORBTN: SetTextColor((HDC)wparam, COL_TEXT); SetBkMode((HDC)wparam, TRANSPARENT); return (INT_PTR)g_hBrBg;
    case WM_DRAWITEM:
    {
        LPDRAWITEMSTRUCT p = (LPDRAWITEMSTRUCT)lparam;
        if (p->CtlType == ODT_BUTTON) {
            HBRUSH h = (p->itemState & ODS_SELECTED) ? g_hBrBtnPush : g_hBrBtn;
            FillRect(p->hDC, &p->rcItem, h);
            SetTextColor(p->hDC, COL_TEXT); SetBkMode(p->hDC, TRANSPARENT);
            WCHAR t[32]; GetWindowTextW(p->hwndItem, t, 32);
            DrawTextW(p->hDC, t, -1, &p->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        return FALSE;
    }

    case WM_SIZE: if(state) UpdateLayout(hwnd, state); return TRUE;
    case WM_VSCROLL: if(state) {
        SCROLLINFO si; si.cbSize = sizeof(SCROLLINFO); si.fMask = SIF_ALL; GetScrollInfo(hwnd, SB_VERT, &si);
        int pos = si.nPos;
        switch (LOWORD(wparam)) { case SB_LINEUP: pos -= 10; break; case SB_LINEDOWN: pos += 10; break; case SB_PAGEUP: pos -= si.nPage; break; case SB_PAGEDOWN: pos += si.nPage; break; case SB_THUMBTRACK: pos = si.nTrackPos; break; }
        if (pos < 0) pos = 0; if (pos > (int)(si.nMax - si.nPage)) pos = si.nMax - si.nPage;
        state->scrollY = pos; UpdateLayout(hwnd, state); return TRUE;
    }
    case WM_MOUSEWHEEL: if(state) {
        int delta = GET_WHEEL_DELTA_WPARAM(wparam); int newY = state->scrollY - (delta / WHEEL_DELTA * 30);
        RECT rc; GetClientRect(hwnd, &rc); int max = state->totalContentHeight - (rc.bottom - rc.top);
        if (max < 0) max = 0; if (newY < 0) newY = 0; if (newY > max) newY = max;
        state->scrollY = newY; UpdateLayout(hwnd, state); return TRUE;
    }
    case WM_HSCROLL: 
        if (lparam) { HWND hS = (HWND)lparam; int id = GetDlgCtrlID(hS); int pos = SendMessage(hS, TBM_GETPOS, 0, 0); SetDlgItemInt(hwnd, id + 4, pos, FALSE); } return TRUE;

    case WM_COMMAND:
    {
        int id = LOWORD(wparam); int code = HIWORD(wparam);
        
        if (id == IDCANCEL) {
            DestroyWindow(hwnd);
            return TRUE;
        }

        if (id == IDC_EDIT_BTN) {
            state->isEditingText = !state->isEditingText;
            HWND hIn = GetDlgItem(hwnd, IDC_MAIN_INPUT);
            HWND hBtn = GetDlgItem(hwnd, IDC_EDIT_BTN);
            if (state->isEditingText) { SendMessage(hIn, EM_SETREADONLY, FALSE, 0); SetWindowTextW(hBtn, L"完了"); ClearRows(state); SetFocus(hIn); }
            else { SendMessage(hIn, EM_SETREADONLY, TRUE, 0); SetWindowTextW(hBtn, L"編集"); CreateRows(hwnd, state); }
        }
        else if (id == IDC_APPLY_BTN) { 
            if (state->isEditingText) { MessageBoxW(GetActiveWindow(), L"「完了」ボタンを押して確定してください", L"確認", MB_OK); return TRUE; }

            std::wstring fullText = L"";
            for(auto& r : state->rows) {
                wchar_t sz[10], fn[64], hex[16];
                GetWindowTextW(r.hValInput, sz, 10); GetWindowTextW(r.hCombo, fn, 64);
                bool b = SendMessage(r.hBold, BM_GETCHECK, 0, 0); bool i = SendMessage(r.hItalic, BM_GETCHECK, 0, 0);
                swprintf_s(hex, 16, L"%02X%02X%02X", GetRValue(r.color), GetGValue(r.color), GetBValue(r.color));
                fullText += L"<s"; fullText += sz; fullText += L","; fullText += fn; fullText += L","; if(b) fullText += L"B"; if(i) fullText += L"I";
                fullText += L"><#"; fullText += hex; fullText += L">"; fullText += r.character;
            }

            if (g_my_edit_handle) {
                g_my_edit_handle->call_edit_section_param(&fullText, HandleApplyCallback); 
            }
        }
        else if (id == IDC_RESET_BTN) { CreateRows(hwnd, state); }
        else if (id == IDC_CONFIG_BTN) {
            static DialogBuilder cfg;
            cfg.Begin(L"デフォルト設定", 0, 0, 300, 180, WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE|DS_MODALFRAME|DS_SETFONT);
            DialogBoxIndirectParamW(GetModuleHandle(NULL), cfg.GetTemplate(), hwnd, ConfigDlgProc, 0);
        }
        else if (code == EN_CHANGE && id >= ROW_ID_BASE) {
            if ((id % 10) == ID_OFFSET_VAL) { int val = GetDlgItemInt(hwnd, id, NULL, FALSE); SendDlgItemMessage(hwnd, id - 4, TBM_SETPOS, TRUE, val); }
            else if ((id % 10) == ID_OFFSET_CODE) { wchar_t buf[16]; GetWindowTextW((HWND)lparam, buf, 16); COLORREF c = HexStrToColor(buf); if (c != -1) { int idx = (id - ROW_ID_BASE) / 10; if(idx < (int)state->rows.size()) state->rows[idx].color = c; } }
        }
        else if (id >= ROW_ID_BASE && (id % 10) == ID_OFFSET_COLOR) {
            int idx = (id - ROW_ID_BASE) / 10;
            CHOOSECOLORW cc = { sizeof(cc), hwnd, 0, state->rows[idx].color, g_customColors, CC_FULLOPEN|CC_RGBINIT };
            if (ChooseColorW(&cc)) { state->rows[idx].color = cc.rgbResult; wchar_t hex[10]; ColorToHexStr(cc.rgbResult, hex, 10); SetWindowTextW(state->rows[idx].hColorCode, hex); }
        }
        return TRUE;
    }
    }
    return FALSE;
}

// ==============================================================================
//  プラグイン エントリーポイント (登録処理)
// ==============================================================================

// 右クリック起動用
void ShowEditorWindow(Au::EDIT_SECTION* edit) {
    Au::OBJECT_HANDLE obj = edit->get_focus_object();
    if (!obj) { MessageBoxW(NULL, L"オブジェクトを選択してください", L"エラー", MB_OK); return; }
    const char* alias = edit->get_object_alias(obj);
    if (!alias) return;
    std::string txtUtf8 = ExtractTextFromAlias(alias);

    // モードレス用にヒープ領域に状態を確保
    EditorState* popupState = new EditorState();
    popupState->rawText = Utf8ToWide(txtUtf8.c_str());
    popupState->isPopup = true;

    static DialogBuilder db;
    // モードレスダイアログとして作成
    db.Begin(L"文字別エディタ", 0, 0, 300, 400, WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_VISIBLE|DS_MODALFRAME|DS_SETFONT);
    CreateDialogIndirectParamW(GetModuleHandle(NULL), db.GetTemplate(), NULL, DlgProc, (LPARAM)popupState);
}

// プラグイン登録
EXTERN_C __declspec(dllexport) void RegisterPlugin(Au::HOST_APP_TABLE* host) {
    host->set_plugin_information(L"文字別詳細エディタ V2.0");
    g_hBrBg = CreateSolidBrush(COL_BG);
    g_hBrBtn = CreateSolidBrush(COL_BTN_BG);
    g_hBrBtnPush = CreateSolidBrush(COL_BTN_PUSH);
    g_hBrEdit = CreateSolidBrush(COL_EDIT_BG);

    // 1. ドッキングウィンドウの登録
    static DialogBuilder db;
    db.Begin(L"文字別エディタ", 0, 0, 300, 200); 
    HWND hwnd = CreateDialogIndirectParamW(GetModuleHandle(NULL), db.GetTemplate(), NULL, DlgProc, (LPARAM)&g_dockedState);
    if (hwnd) {
        host->register_window_client(L"文字別エディタ", hwnd);
        g_my_edit_handle = host->create_edit_handle();
    }

    // 2. 右クリックメニューへの登録
    host->register_object_menu(L"文字別詳細エディタ", ShowEditorWindow);
}

// 終了処理
EXTERN_C __declspec(dllexport) bool InitializePlugin(DWORD version) { return true; }
EXTERN_C __declspec(dllexport) void UninitializePlugin() {
    DeleteObject(g_hBrBg);
    DeleteObject(g_hBrBtn);
    DeleteObject(g_hBrBtnPush);
    DeleteObject(g_hBrEdit);
}