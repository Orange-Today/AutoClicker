/*
 * Copyright (C) 2026 老坑同志
 * 自动按键器 - 游戏兼容版（键盘+鼠标连点）
 * 编译：gcc -static -mwindows -o AutoClicker.exe autoclicker.c -lcomctl32 -luser32 -lgdi32 -lwinmm
 */

#define WINVER 0x0501
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "winmm.lib")

// 控件ID
#define ID_LIST_BOX        1001
#define ID_BTN_EDIT_CFG    1002
#define ID_BTN_RELOAD      1003
#define ID_BTN_START       1004
#define ID_BTN_STOP        1005
#define ID_CHK_LOOP        1006
#define ID_STATIC_HINT     1007
#define ID_STATIC_HOTKEY   1008
#define ID_STATIC_SIGNATURE  1009

// 鼠标控件ID
#define ID_COMBO_MOUSE_TYPE   2001
#define ID_COMBO_MOUSE_SPEED  2002
#define ID_EDIT_MOUSE_DELAY   2003
#define ID_BTN_MOUSE_START    2004
#define ID_BTN_MOUSE_STOP     2005
#define ID_STATIC_MOUSE_HOTKEY 2006

// 自定义消息：键盘线程结束后通知界面线程
#define WM_APP_KEYBOARD_DONE (WM_APP + 1)
// 自定义消息：低级键盘钩子检测到开关键，切换开始/停止
#define WM_APP_TOGGLE_KEYBOARD (WM_APP + 2)
#define WM_APP_TOGGLE_MOUSE    (WM_APP + 3)

// 按键项结构
typedef struct KeyItem {
    char szKey[64];
    DWORD dwDelay;
    struct KeyItem* next;
} KeyItem;

KeyItem* g_pHead = NULL;
KeyItem* g_pTail = NULL;
HWND     g_hListBox = NULL;
HWND     g_hMainWnd = NULL;
HANDLE   g_hThread = NULL;
volatile BOOL g_bRunning = FALSE;
volatile DWORD g_dwInjectHotKeyTick = 0;  // 最近一次模拟发送开关键的时间
BOOL     g_bLoopForever = FALSE;
char     g_szConfigPath[MAX_PATH];
UINT     g_uHotKey = VK_F6;           // 键盘默认 F6
char     g_szHotKeyName[32];
HHOOK    g_hKeyboardHook = NULL;      // 低级键盘钩子（监听开关键）
BOOL     g_bKeyHotKeyDown = FALSE;    // 开关键是否已按下（防长按重复触发）
BOOL     g_bMouseHotKeyDown = FALSE;

// 鼠标连点相关
volatile BOOL g_bMouseRunning = FALSE;
HANDLE   g_hMouseThread = NULL;
UINT     g_uMouseHotKey = VK_F4;      // 鼠标默认 F4
char     g_szMouseHotKeyName[32];
int      g_mouseClickType = 0;        // 0=左键,1=右键,2=中键
int      g_mouseDelay = 100;          // 毫秒
HWND     g_hComboMouseType = NULL;
HWND     g_hComboMouseSpeed = NULL;
HWND     g_hEditMouseDelay = NULL;
HWND     g_hBtnMouseStart = NULL;
HWND     g_hBtnMouseStop = NULL;
HWND     g_hStaticMouseHotkey = NULL;

// 通知设置（1=开启，0=关闭）
int      g_bNotifySound = 1;
int      g_bNotifyFlash = 1;

// 函数声明
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
void    LoadConfig();
void    SaveDefaultConfig();
void    RefreshListBox();
void    FreeKeyList();
void    EditConfigFile();
void    OnStart();
void    OnStop();
void    NotifySound(DWORD dwType);
void    NotifyFlashStart();
void    NotifyFlashStop();
void    RegisterHotKeyCtrl();
void    UnregisterHotKeyCtrl();
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
DWORD WINAPI ThreadProc(LPVOID);
void    SendCombinedKey(const char* keySeq);
void    GetKeyNameByVK(UINT vk, char* out);
UINT    ParseHotkeyFromString(const char* str);
void    GetConfigPath();
BOOL    IsAdmin();

// 鼠标函数
void    OnMouseStart();
void    OnMouseStop();
DWORD WINAPI MouseThreadProc(LPVOID);
void    SendMouseClick(int type);
void    SaveMouseConfig(FILE* f);
void    LoadMouseConfigLine(const char* line);

// 检查管理员权限
BOOL IsAdmin() {
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
    PSID AdministratorsGroup;
    BOOL isAdmin = FALSE;
    if (AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0,0,0,0,0,0, &AdministratorsGroup)) {
        CheckTokenMembership(NULL, AdministratorsGroup, &isAdmin);
        FreeSid(AdministratorsGroup);
    }
    return isAdmin;
}

// 获取配置文件路径
void GetConfigPath() {
    GetModuleFileName(NULL, g_szConfigPath, MAX_PATH);
    char* p = strrchr(g_szConfigPath, '\\');
    if (p) p[1] = '\0';
    strcat(g_szConfigPath, "config.txt");
}

// 虚拟键码转可读名称
void GetKeyNameByVK(UINT vk, char* out) {
    if (vk >= 'A' && vk <= 'Z') { out[0] = (char)vk; out[1] = '\0'; }
    else if (vk >= '0' && vk <= '9') { out[0] = (char)vk; out[1] = '\0'; }
    else if (vk >= VK_F1 && vk <= VK_F12) sprintf(out, "F%d", vk - VK_F1 + 1);
    else if (vk == VK_RETURN) strcpy(out, "Enter");
    else if (vk == VK_TAB) strcpy(out, "Tab");
    else if (vk == VK_SPACE) strcpy(out, "Space");
    else if (vk == VK_ESCAPE) strcpy(out, "Esc");
    else if (vk == VK_BACK) strcpy(out, "Backspace");
    else if (vk == VK_CONTROL) strcpy(out, "Ctrl");
    else if (vk == VK_MENU) strcpy(out, "Alt");
    else if (vk == VK_SHIFT) strcpy(out, "Shift");
    else if (vk == VK_LWIN) strcpy(out, "Win");
    else if (vk == VK_CAPITAL) strcpy(out, "CapsLock");
    else if (vk == VK_LEFT) strcpy(out, "Left");
    else if (vk == VK_RIGHT) strcpy(out, "Right");
    else if (vk == VK_UP) strcpy(out, "Up");
    else if (vk == VK_DOWN) strcpy(out, "Down");
    else if (vk == VK_INSERT) strcpy(out, "Insert");
    else if (vk == VK_DELETE) strcpy(out, "Delete");
    else if (vk == VK_HOME) strcpy(out, "Home");
    else if (vk == VK_END) strcpy(out, "End");
    else if (vk == VK_PRIOR) strcpy(out, "PageUp");
    else if (vk == VK_NEXT) strcpy(out, "PageDown");
    else if (vk == VK_SNAPSHOT) strcpy(out, "PrintScreen");
    else if (vk == VK_PAUSE) strcpy(out, "Pause");
    else if (vk == VK_RCONTROL) strcpy(out, "RCtrl");
    else if (vk == VK_RMENU) strcpy(out, "RAlt");
    else if (vk == VK_RSHIFT) strcpy(out, "RShift");
    else if (vk == VK_RWIN) strcpy(out, "RWin");
    else if (vk == VK_APPS) strcpy(out, "Menu");
    else if (vk == VK_NUMLOCK) strcpy(out, "NumLock");
    else if (vk == VK_SCROLL) strcpy(out, "ScrollLock");
    else if (vk == VK_NUMPAD0) strcpy(out, "Num0");
    else if (vk == VK_NUMPAD1) strcpy(out, "Num1");
    else if (vk == VK_NUMPAD2) strcpy(out, "Num2");
    else if (vk == VK_NUMPAD3) strcpy(out, "Num3");
    else if (vk == VK_NUMPAD4) strcpy(out, "Num4");
    else if (vk == VK_NUMPAD5) strcpy(out, "Num5");
    else if (vk == VK_NUMPAD6) strcpy(out, "Num6");
    else if (vk == VK_NUMPAD7) strcpy(out, "Num7");
    else if (vk == VK_NUMPAD8) strcpy(out, "Num8");
    else if (vk == VK_NUMPAD9) strcpy(out, "Num9");
    else if (vk == VK_DECIMAL) strcpy(out, "NumDel");
    else if (vk == VK_DIVIDE) strcpy(out, "NumDiv");
    else if (vk == VK_MULTIPLY) strcpy(out, "NumMul");
    else if (vk == VK_SUBTRACT) strcpy(out, "NumSub");
    else if (vk == VK_ADD) strcpy(out, "NumAdd");
    else if (vk == 0xC0) strcpy(out, "`");
    else if (vk == 0xDC) strcpy(out, "\\");
    else sprintf(out, "0x%02X", vk);
}

// 从字符串解析热键（支持直接写 ` 和 \）
UINT ParseHotkeyFromString(const char* str) {
    char* endptr; long val = strtol(str, &endptr, 10);
    if (*endptr == '\0' && val >= 1 && val <= 255) return (UINT)val;
    if (strlen(str) >= 2 && (str[0] == 'F' || str[0] == 'f')) {
        int num = atoi(str + 1);
        if (num >= 1 && num <= 12) return VK_F1 + (num - 1);
    }
    if (strlen(str) == 1 && isalpha(str[0])) return toupper(str[0]);
    if (stricmp(str, "Enter") == 0) return VK_RETURN;
    if (stricmp(str, "Tab") == 0) return VK_TAB;
    if (stricmp(str, "Space") == 0) return VK_SPACE;
    if (stricmp(str, "Esc") == 0) return VK_ESCAPE;
    if (stricmp(str, "Backspace") == 0) return VK_BACK;
    if (stricmp(str, "Ctrl") == 0) return VK_CONTROL;
    if (stricmp(str, "Alt") == 0) return VK_MENU;
    if (stricmp(str, "Shift") == 0) return VK_SHIFT;
    if (stricmp(str, "Win") == 0) return VK_LWIN;
    if (stricmp(str, "CapsLock") == 0) return VK_CAPITAL;
    if (stricmp(str, "Left") == 0) return VK_LEFT;
    if (stricmp(str, "Right") == 0) return VK_RIGHT;
    if (stricmp(str, "Up") == 0) return VK_UP;
    if (stricmp(str, "Down") == 0) return VK_DOWN;
    if (strcmp(str, "左") == 0) return VK_LEFT;
    if (strcmp(str, "右") == 0) return VK_RIGHT;
    if (strcmp(str, "上") == 0) return VK_UP;
    if (strcmp(str, "下") == 0) return VK_DOWN;
    if (stricmp(str, "Delete") == 0) return VK_DELETE;
    if (stricmp(str, "Insert") == 0) return VK_INSERT;
    if (stricmp(str, "Home") == 0) return VK_HOME;
    if (stricmp(str, "End") == 0) return VK_END;
    if (stricmp(str, "PageUp") == 0) return VK_PRIOR;
    if (stricmp(str, "PageDown") == 0) return VK_NEXT;
    if (stricmp(str, "PrintScreen") == 0) return VK_SNAPSHOT;
    if (stricmp(str, "Pause") == 0) return VK_PAUSE;
    if (stricmp(str, "NumLock") == 0) return VK_NUMLOCK;
    if (stricmp(str, "ScrollLock") == 0) return VK_SCROLL;
    if (stricmp(str, "Num0") == 0) return VK_NUMPAD0;
    if (stricmp(str, "Num1") == 0) return VK_NUMPAD1;
    if (stricmp(str, "Num2") == 0) return VK_NUMPAD2;
    if (stricmp(str, "Num3") == 0) return VK_NUMPAD3;
    if (stricmp(str, "Num4") == 0) return VK_NUMPAD4;
    if (stricmp(str, "Num5") == 0) return VK_NUMPAD5;
    if (stricmp(str, "Num6") == 0) return VK_NUMPAD6;
    if (stricmp(str, "Num7") == 0) return VK_NUMPAD7;
    if (stricmp(str, "Num8") == 0) return VK_NUMPAD8;
    if (stricmp(str, "Num9") == 0) return VK_NUMPAD9;
    if (stricmp(str, "NumDel") == 0) return VK_DECIMAL;
    if (stricmp(str, "NumDiv") == 0) return VK_DIVIDE;
    if (stricmp(str, "NumMul") == 0) return VK_MULTIPLY;
    if (stricmp(str, "NumSub") == 0) return VK_SUBTRACT;
    if (stricmp(str, "NumAdd") == 0) return VK_ADD;
    if (stricmp(str, "RCtrl") == 0) return VK_RCONTROL;
    if (stricmp(str, "RAlt") == 0) return VK_RMENU;
    if (stricmp(str, "RShift") == 0) return VK_RSHIFT;
    if (stricmp(str, "RWin") == 0) return VK_RWIN;
    if (stricmp(str, "Menu") == 0) return VK_APPS;
    if (strcmp(str, "`") == 0) return 0xC0;
    if (strcmp(str, "\\") == 0) return 0xDC;
    return VK_F4;
}

// 保存鼠标配置到文件
void SaveMouseConfig(FILE* f) {
    fprintf(f, "# 鼠标连点配置\n");
    char keyName[32];
    GetKeyNameByVK(g_uMouseHotKey, keyName);
    fprintf(f, "MouseHotkey=%s\n", keyName);
    const char* typeStr = (g_mouseClickType == 0) ? "left" : (g_mouseClickType == 1) ? "right" : "middle";
    fprintf(f, "MouseClickType=%s\n", typeStr);
    fprintf(f, "MouseDelay=%d\n", g_mouseDelay);
    fprintf(f, "# ===================================\n\n");
}

// 加载鼠标配置行
void LoadMouseConfigLine(const char* line) {
    if (strnicmp(line, "MouseHotkey=", 12) == 0) {
        const char* keyStr = line + 12;
        while (isspace(*keyStr)) keyStr++;
        g_uMouseHotKey = ParseHotkeyFromString(keyStr);
        GetKeyNameByVK(g_uMouseHotKey, g_szMouseHotKeyName);
    } else if (strnicmp(line, "MouseClickType=", 15) == 0) {
        const char* typeStr = line + 15;
        while (isspace(*typeStr)) typeStr++;
        if (stricmp(typeStr, "left") == 0) g_mouseClickType = 0;
        else if (stricmp(typeStr, "right") == 0) g_mouseClickType = 1;
        else if (stricmp(typeStr, "middle") == 0) g_mouseClickType = 2;
    } else if (strnicmp(line, "MouseDelay=", 11) == 0) {
        const char* valStr = line + 11;
        while (isspace(*valStr)) valStr++;
        int val = atoi(valStr);
        if (val > 0) g_mouseDelay = val;
    }
}

// 生成默认配置文件（包含键盘和鼠标配置）
void SaveDefaultConfig() {
    FILE* f = fopen(g_szConfigPath, "w");
    if (!f) return;
    fprintf(f, "# ========== 自动按键器配置 ==========\n");
    fprintf(f, "# 键盘开关键：Hotkey=键名\n");
    fprintf(f, "# 支持的键名示例：\n");
    fprintf(f, "#   字母数字：A-Z, 0-9\n");
    fprintf(f, "#   功能键：F1-F12\n");
    fprintf(f, "#   方向键：Left, Right, Up, Down\n");
    fprintf(f, "#   控制键：Enter, Tab, Space, Esc, Backspace, CapsLock\n");
    fprintf(f, "#   编辑键：Delete, Insert, Home, End, PageUp, PageDown\n");
    fprintf(f, "#   特殊键：PrintScreen, Pause, NumLock, ScrollLock, Menu (右键菜单键)\n");
    fprintf(f, "#   修饰键：Ctrl, Alt, Shift, Win, RCtrl, RAlt, RShift, RWin\n");
    fprintf(f, "#   小键盘数字：Num0-Num9\n");
    fprintf(f, "#   小键盘符号：NumDel(.), NumDiv(/), NumMul(*), NumSub(-), NumAdd(+)\n");
    fprintf(f, "#   符号键：` (反引号), \\ (反斜杠), 以及 [ ] ; ' , . / 等 —— 直接写字符即可；! @ # 等需按Shift的符号会自动补Shift\n");
    fprintf(f, "#   组合键示例：Ctrl+C, Alt+Tab, Win+R, Shift+1(输出!)\n");
    fprintf(f, "Hotkey=F6\n\n");
    fprintf(f, "# 键盘按键序列格式：按键名 延时(ms)\n");
    fprintf(f, "# ===================================\n");
    fprintf(f, "# 示例（可删除或修改）：\n");
    fprintf(f, "A 500\n");
    fprintf(f, "Num1 300\n");
    fprintf(f, "Ctrl+C 200\n");
    fprintf(f, "Delete 400\n");
    fprintf(f, "PrintScreen 100\n");
    fprintf(f, "Left 50\n");
    fprintf(f, "CapsLock 100\n");
    fprintf(f, "` 100\n");
    fprintf(f, "\\ 100\n");
    fprintf(f, "# ===================================\n\n");
    fprintf(f, "# 通知设置：1=开启，0=关闭\n");
    fprintf(f, "NotifySound=1\n");
    fprintf(f, "NotifyFlash=1\n\n");
    SaveMouseConfig(f);
    fclose(f);
}

// 加载配置（键盘 + 鼠标）
void LoadConfig() {
    // 运行中重新加载会释放按键链表，先停掉线程避免访问已释放内存
    if (g_bRunning) {
        OnStop();
        if (g_hThread) {
            WaitForSingleObject(g_hThread, 2000);
            CloseHandle(g_hThread);
            g_hThread = NULL;
        }
    }
    FreeKeyList();
    FILE* f = fopen(g_szConfigPath, "r");
    if (!f) {
        SaveDefaultConfig();
        f = fopen(g_szConfigPath, "r");
        if (!f) return;
    }

    UINT newHotKey = g_uHotKey;
    UINT newMouseHotKey = g_uMouseHotKey;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len > 0 && line[len-1] == '\n') line[--len] = '\0';
        if (len > 0 && line[len-1] == '\r') line[--len] = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;

        // 键盘热键
        if (strnicmp(line, "Hotkey=", 7) == 0) {
            const char* keyStr = line + 7;
            while (isspace(*keyStr)) keyStr++;
            newHotKey = ParseHotkeyFromString(keyStr);
            continue;
        }
        // 通知设置
        if (strnicmp(line, "NotifySound=", 12) == 0) {
            const char* valStr = line + 12;
            while (isspace(*valStr)) valStr++;
            g_bNotifySound = (atoi(valStr) != 0);
            continue;
        }
        if (strnicmp(line, "NotifyFlash=", 12) == 0) {
            const char* valStr = line + 12;
            while (isspace(*valStr)) valStr++;
            g_bNotifyFlash = (atoi(valStr) != 0);
            continue;
        }
        // 鼠标配置
        if (strnicmp(line, "Mouse", 5) == 0) {
            LoadMouseConfigLine(line);
            continue;
        }
        // 键盘按键序列
        char key[64] = {0};
        int delay = 0;
        if (sscanf(line, "%63s %d", key, &delay) == 2 && delay > 0) {
            KeyItem* pNew = (KeyItem*)malloc(sizeof(KeyItem));
            if (pNew) {
                strncpy(pNew->szKey, key, 63);
                pNew->szKey[63] = '\0';
                pNew->dwDelay = delay;
                pNew->next = NULL;
                if (!g_pHead) g_pHead = g_pTail = pNew;
                else { g_pTail->next = pNew; g_pTail = pNew; }
            }
        }
    }
    fclose(f);

    // 更新键盘热键
    if (newHotKey != g_uHotKey) {
        UnregisterHotKeyCtrl();
        g_uHotKey = newHotKey;
        RegisterHotKeyCtrl();
    }
    GetKeyNameByVK(g_uHotKey, g_szHotKeyName);
    if (g_hMainWnd) {
        char disp[128];
        sprintf(disp, "当前键盘热键: %s", g_szHotKeyName);
        SetWindowText(GetDlgItem(g_hMainWnd, ID_STATIC_HOTKEY), disp);
    }

    // 更新鼠标热键（无条件重新注册，确保配置文件中的值生效）
    if (g_hMainWnd) {
        UnregisterHotKey(g_hMainWnd, 2);
        RegisterHotKey(g_hMainWnd, 2, 0, g_uMouseHotKey);
        GetKeyNameByVK(g_uMouseHotKey, g_szMouseHotKeyName);
        char disp[128];
        sprintf(disp, "当前鼠标热键: %s", g_szMouseHotKeyName);
        SetWindowText(g_hStaticMouseHotkey, disp);
    }

    RefreshListBox();
}

void EditConfigFile() { ShellExecute(NULL, "open", "notepad.exe", g_szConfigPath, NULL, SW_SHOWNORMAL); }
void RegisterHotKeyCtrl() {
    UnregisterHotKeyCtrl();
    if (g_hMainWnd) RegisterHotKey(g_hMainWnd, 1, 0, g_uHotKey);
}
void UnregisterHotKeyCtrl() { if (g_hMainWnd) UnregisterHotKey(g_hMainWnd, 1); }

// 低级键盘钩子：直接监听物理按键，不依赖 RegisterHotKey。
// 游戏/网页抢占键盘时 RegisterHotKey 可能收不到，这里用 LLKHF_INJECTED 过滤掉程序自己模拟的按键。
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION) {
        KBDLLHOOKSTRUCT* p = (KBDLLHOOKSTRUCT*)lParam;
        if ((p->flags & LLKHF_INJECTED) == 0) {
            BOOL bDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
            BOOL bUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
            if (p->vkCode == g_uHotKey) {
                if (bDown && !g_bKeyHotKeyDown) {
                    g_bKeyHotKeyDown = TRUE;
                    if (g_hMainWnd) PostMessage(g_hMainWnd, WM_APP_TOGGLE_KEYBOARD, 0, 0);
                } else if (bUp) {
                    g_bKeyHotKeyDown = FALSE;
                }
                return 1;  // 吞掉开关键，避免传到游戏里
            }
            if (p->vkCode == g_uMouseHotKey) {
                if (bDown && !g_bMouseHotKeyDown) {
                    g_bMouseHotKeyDown = TRUE;
                    if (g_hMainWnd) PostMessage(g_hMainWnd, WM_APP_TOGGLE_MOUSE, 0, 0);
                } else if (bUp) {
                    g_bMouseHotKeyDown = FALSE;
                }
                return 1;
            }
        }
    }
    return CallNextHookEx(g_hKeyboardHook, nCode, wParam, lParam);
}

void RefreshListBox() {
    SendMessage(g_hListBox, LB_RESETCONTENT, 0, 0);
    KeyItem* p = g_pHead;
    while (p) {
        char buf[128];
        sprintf(buf, "%s  [%d ms]", p->szKey, p->dwDelay);
        SendMessage(g_hListBox, LB_ADDSTRING, 0, (LPARAM)buf);
        p = p->next;
    }
}

void FreeKeyList() {
    KeyItem* p = g_pHead;
    while (p) {
        KeyItem* next = p->next;
        free(p);
        p = next;
    }
    g_pHead = g_pTail = NULL;
}

WORD GetScanCode(WORD vk) { return MapVirtualKey(vk, 0); }

// 判断是否为扩展键（方向键、编辑键区、右 Ctrl/Alt 等，需要 0xE0 前缀）
BOOL IsExtendedKey(WORD vk) {
    switch (vk) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
        case VK_PRIOR: case VK_NEXT:
        case VK_DIVIDE: case VK_NUMLOCK:
        case VK_RCONTROL: case VK_RMENU:
        case VK_LWIN: case VK_RWIN: case VK_APPS:
        case VK_SNAPSHOT:
            return TRUE;
        default:
            return FALSE;
    }
}

// 填充键盘事件：同时写入虚拟键码和扫描码，扩展键带 KEYEVENTF_EXTENDEDKEY
void FillKeyEvent(INPUT* ip, WORD vk, BOOL bUp) {
    ip->type = INPUT_KEYBOARD;
    ip->ki.wVk = vk;
    ip->ki.wScan = GetScanCode(vk);
    ip->ki.dwFlags = 0;
    if (IsExtendedKey(vk)) ip->ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (bUp) ip->ki.dwFlags |= KEYEVENTF_KEYUP;
}

// 按下后保持一段时间再弹起，网页游戏/按帧轮询的游戏才能检测到按键
#define KEY_HOLD_MS 40

void TapKey(WORD vk) {
    INPUT ip;
    FillKeyEvent(&ip, vk, FALSE);
    SendInput(1, &ip, sizeof(INPUT));
    Sleep(KEY_HOLD_MS);
    FillKeyEvent(&ip, vk, TRUE);
    SendInput(1, &ip, sizeof(INPUT));
}

// 发送组合键（支持完整键盘，包括 ` 和 \）
void SendCombinedKey(const char* keySeq) {
    BOOL bCtrl = FALSE, bAlt = FALSE, bShift = FALSE, bWin = FALSE;
    char mainKey[16] = {0};
    const char* p = keySeq;

    while (*p) {
        if (strncmp(p, "Ctrl+", 5) == 0) { bCtrl = TRUE; p += 5; }
        else if (strncmp(p, "Alt+", 4) == 0) { bAlt = TRUE; p += 4; }
        else if (strncmp(p, "Shift+", 6) == 0) { bShift = TRUE; p += 6; }
        else if (strncmp(p, "Win+", 4) == 0) { bWin = TRUE; p += 4; }
        else break;
    }
    strncpy(mainKey, p, sizeof(mainKey)-1);

    // 无主键 -> 单独发送修饰键
    if (strlen(mainKey) == 0) {
        if (bCtrl) TapKey(VK_CONTROL);
        if (bAlt)  TapKey(VK_MENU);
        if (bShift) TapKey(VK_SHIFT);
        if (bWin)  TapKey(VK_LWIN);
        return;
    }

    // 转换主键
    WORD vk = 0;
    // 单字符处理（包括字母、数字、符号键）
    if (strlen(mainKey) == 1) {
        char c = mainKey[0];
        if (c == '`') {
            vk = 0xC0;
        } else if (c == '\\') {
            vk = 0xDC;
        } else if (isalpha((unsigned char)c)) {
            // 字母键直接用大写虚拟键码；VkKeyScanA 会把大写字母判定为需要 Shift，导致每次按键都按一下 Shift
            vk = (WORD)toupper((unsigned char)c);
        } else if (isprint((unsigned char)c)) {
            // 用 VkKeyScanA 转换任意可打印字符（[ ] ; ' , . / 等符号都能识别），
            // 返回值低位是虚拟键码，高位表示是否需要按修饰键
            SHORT ks = VkKeyScanA(c);
            if (ks == -1) {
                vk = 0;
            } else {
                vk = (WORD)(ks & 0xFF);
                if (ks & 0x0100) bShift = TRUE;  // 该字符需要按住 Shift（如 ! @ # 及大写字母）
            }
        }
    }
    // 多字符或字符串比较
    if (vk == 0) {
        if (strcmp(mainKey, "Enter") == 0) vk = VK_RETURN;
        else if (strcmp(mainKey, "Tab") == 0) vk = VK_TAB;
        else if (strcmp(mainKey, "Space") == 0) vk = VK_SPACE;
        else if (strcmp(mainKey, "Esc") == 0) vk = VK_ESCAPE;
        else if (strcmp(mainKey, "Backspace") == 0) vk = VK_BACK;
        else if (strcmp(mainKey, "Ctrl") == 0) vk = VK_CONTROL;
        else if (strcmp(mainKey, "Alt") == 0) vk = VK_MENU;
        else if (strcmp(mainKey, "Shift") == 0) vk = VK_SHIFT;
        else if (strcmp(mainKey, "Win") == 0) vk = VK_LWIN;
        else if (strcmp(mainKey, "CapsLock") == 0) vk = VK_CAPITAL;
        else if (stricmp(mainKey, "Left") == 0 || strcmp(mainKey, "左") == 0) vk = VK_LEFT;
        else if (stricmp(mainKey, "Right") == 0 || strcmp(mainKey, "右") == 0) vk = VK_RIGHT;
        else if (stricmp(mainKey, "Up") == 0 || strcmp(mainKey, "上") == 0) vk = VK_UP;
        else if (stricmp(mainKey, "Down") == 0 || strcmp(mainKey, "下") == 0) vk = VK_DOWN;
        else if (stricmp(mainKey, "Menu") == 0) vk = VK_APPS;
        else if (strcmp(mainKey, "Delete") == 0) vk = VK_DELETE;
        else if (strcmp(mainKey, "Insert") == 0) vk = VK_INSERT;
        else if (strcmp(mainKey, "Home") == 0) vk = VK_HOME;
        else if (strcmp(mainKey, "End") == 0) vk = VK_END;
        else if (strcmp(mainKey, "PageUp") == 0) vk = VK_PRIOR;
        else if (strcmp(mainKey, "PageDown") == 0) vk = VK_NEXT;
        else if (strcmp(mainKey, "PrintScreen") == 0) vk = VK_SNAPSHOT;
        else if (strcmp(mainKey, "Pause") == 0) vk = VK_PAUSE;
        else if (strcmp(mainKey, "NumLock") == 0) vk = VK_NUMLOCK;
        else if (strcmp(mainKey, "ScrollLock") == 0) vk = VK_SCROLL;
        else if (strcmp(mainKey, "Num0") == 0) vk = VK_NUMPAD0;
        else if (strcmp(mainKey, "Num1") == 0) vk = VK_NUMPAD1;
        else if (strcmp(mainKey, "Num2") == 0) vk = VK_NUMPAD2;
        else if (strcmp(mainKey, "Num3") == 0) vk = VK_NUMPAD3;
        else if (strcmp(mainKey, "Num4") == 0) vk = VK_NUMPAD4;
        else if (strcmp(mainKey, "Num5") == 0) vk = VK_NUMPAD5;
        else if (strcmp(mainKey, "Num6") == 0) vk = VK_NUMPAD6;
        else if (strcmp(mainKey, "Num7") == 0) vk = VK_NUMPAD7;
        else if (strcmp(mainKey, "Num8") == 0) vk = VK_NUMPAD8;
        else if (strcmp(mainKey, "Num9") == 0) vk = VK_NUMPAD9;
        else if (strcmp(mainKey, "NumDel") == 0) vk = VK_DECIMAL;
        else if (strcmp(mainKey, "NumDiv") == 0) vk = VK_DIVIDE;
        else if (strcmp(mainKey, "NumMul") == 0) vk = VK_MULTIPLY;
        else if (strcmp(mainKey, "NumSub") == 0) vk = VK_SUBTRACT;
        else if (strcmp(mainKey, "NumAdd") == 0) vk = VK_ADD;
        else if (strncmp(mainKey, "F", 1) == 0) {
            int num = atoi(mainKey + 1);
            if (num >= 1 && num <= 12) vk = VK_F1 + (num - 1);
        }
        else if (strcmp(mainKey, "RWin") == 0) vk = VK_RWIN;
        else if (strcmp(mainKey, "RCtrl") == 0) vk = VK_RCONTROL;
        else if (strcmp(mainKey, "RShift") == 0) vk = VK_RSHIFT;
        else if (strcmp(mainKey, "RAlt") == 0) vk = VK_RMENU;
    }

    if (vk == 0) return;

    // 如果正在模拟的键正好是开关键，记录时间，避免自己触发的热键反复开始/停止
    if (!bCtrl && !bAlt && !bShift && !bWin &&
        (vk == (WORD)g_uHotKey || vk == (WORD)g_uMouseHotKey)) {
        g_dwInjectHotKeyTick = GetTickCount();
    }

    // 按下：修饰键 + 主键（同时带虚拟键码和扫描码，扩展键带 E0 标志）
    INPUT downs[8] = {0};
    int nDown = 0;
    if (bCtrl)  FillKeyEvent(&downs[nDown++], VK_CONTROL, FALSE);
    if (bAlt)   FillKeyEvent(&downs[nDown++], VK_MENU, FALSE);
    if (bShift) FillKeyEvent(&downs[nDown++], VK_SHIFT, FALSE);
    if (bWin)   FillKeyEvent(&downs[nDown++], VK_LWIN, FALSE);
    FillKeyEvent(&downs[nDown++], vk, FALSE);
    SendInput(nDown, downs, sizeof(INPUT));

    // 保持一段时间再弹起，否则网页游戏/按帧轮询的游戏会检测不到按键
    Sleep(KEY_HOLD_MS);

    // 弹起：主键 + 修饰键（逆序）
    INPUT ups[8] = {0};
    int nUp = 0;
    FillKeyEvent(&ups[nUp++], vk, TRUE);
    if (bWin)   FillKeyEvent(&ups[nUp++], VK_LWIN, TRUE);
    if (bShift) FillKeyEvent(&ups[nUp++], VK_SHIFT, TRUE);
    if (bAlt)   FillKeyEvent(&ups[nUp++], VK_MENU, TRUE);
    if (bCtrl)  FillKeyEvent(&ups[nUp++], VK_CONTROL, TRUE);
    SendInput(nUp, ups, sizeof(INPUT));
}

// 声音提示（使用系统内置音效，受 NotifySound 开关控制）
void NotifySound(DWORD dwType) {
    if (g_bNotifySound) MessageBeep(dwType);
}

// 开始任务栏闪烁（持续闪烁直到用户点击窗口，受 NotifyFlash 开关控制）
void NotifyFlashStart() {
    FLASHWINFO fwi;
    if (!g_bNotifyFlash) return;
    if (!g_hMainWnd) return;
    fwi.cbSize = sizeof(FLASHWINFO);
    fwi.hwnd = g_hMainWnd;
    fwi.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    fwi.uCount = 0;
    fwi.dwTimeout = 0;
    FlashWindowEx(&fwi);
}

// 停止任务栏闪烁
void NotifyFlashStop() {
    FLASHWINFO fwi;
    if (!g_hMainWnd) return;
    fwi.cbSize = sizeof(FLASHWINFO);
    fwi.hwnd = g_hMainWnd;
    fwi.dwFlags = FLASHW_STOP;
    fwi.uCount = 0;
    fwi.dwTimeout = 0;
    FlashWindowEx(&fwi);
}

DWORD WINAPI ThreadProc(LPVOID lpParam) {
    while (g_bRunning) {
        KeyItem* p = g_pHead;
        while (p && g_bRunning) {
            SendCombinedKey(p->szKey);
            Sleep(p->dwDelay);
            p = p->next;
        }
        if (!g_bLoopForever) break;
    }
    g_bRunning = FALSE;
    // 通知界面线程回收句柄并恢复按钮；不要在工作线程里直接操作窗口，
    // 否则会和界面线程互相等待，导致按热键停止时界面卡住、重复按键还会重新开始
    if (g_hMainWnd) PostMessage(g_hMainWnd, WM_APP_KEYBOARD_DONE, 0, 0);
    return 0;
}

void OnStart() {
    if (g_bRunning || g_hThread || !g_pHead) return;
    g_bLoopForever = (IsDlgButtonChecked(g_hMainWnd, ID_CHK_LOOP) == BST_CHECKED);
    g_bRunning = TRUE;
    EnableWindow(GetDlgItem(g_hMainWnd, ID_BTN_START), FALSE);
    EnableWindow(GetDlgItem(g_hMainWnd, ID_BTN_STOP), TRUE);
    NotifySound(MB_ICONINFORMATION);
    NotifyFlashStart();
    g_hThread = CreateThread(NULL, 0, ThreadProc, NULL, 0, NULL);
    if (!g_hThread) {
        g_bRunning = FALSE;
        EnableWindow(GetDlgItem(g_hMainWnd, ID_BTN_START), TRUE);
        EnableWindow(GetDlgItem(g_hMainWnd, ID_BTN_STOP), FALSE);
    }
}

void OnStop() {
    if (!g_bRunning) return;
    g_bRunning = FALSE;
    NotifySound(MB_OK);
    NotifyFlashStop();
    // 不在界面线程里等待线程退出，避免界面卡顿；线程结束后会发 WM_APP_KEYBOARD_DONE 回来恢复按钮
    EnableWindow(GetDlgItem(g_hMainWnd, ID_BTN_STOP), FALSE);
}

// 鼠标连点功能
void SendMouseClick(int type) {
    INPUT input = {0};
    input.type = INPUT_MOUSE;
    switch (type) {
        case 0: input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP; break;
        case 1: input.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP; break;
        case 2: input.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_MIDDLEUP; break;
        default: return;
    }
    SendInput(1, &input, sizeof(INPUT));
}

DWORD WINAPI MouseThreadProc(LPVOID lpParam) {
    while (g_bMouseRunning) {
        SendMouseClick(g_mouseClickType);
        Sleep(g_mouseDelay);
    }
    return 0;
}

void OnMouseStart() {
    if (g_bMouseRunning) return;
    g_bMouseRunning = TRUE;
    EnableWindow(g_hBtnMouseStart, FALSE);
    EnableWindow(g_hBtnMouseStop, TRUE);
    NotifySound(MB_ICONINFORMATION);
    NotifyFlashStart();
    g_hMouseThread = CreateThread(NULL, 0, MouseThreadProc, NULL, 0, NULL);
}

void OnMouseStop() {
    if (!g_bMouseRunning) return;
    g_bMouseRunning = FALSE;
    NotifySound(MB_OK);
    NotifyFlashStop();
    if (g_hMouseThread) {
        WaitForSingleObject(g_hMouseThread, 1000);
        CloseHandle(g_hMouseThread);
        g_hMouseThread = NULL;
    }
    EnableWindow(g_hBtnMouseStart, TRUE);
    EnableWindow(g_hBtnMouseStop, FALSE);
}

// 防抖：钩子和 RegisterHotKey 可能同时收到同一次按键，避免切换两次
volatile DWORD g_dwLastToggleTick = 0;

void ToggleKeyboard() {
    DWORD now = GetTickCount();
    if (now - g_dwLastToggleTick < 150) return;
    g_dwLastToggleTick = now;
    if (g_bRunning) OnStop(); else OnStart();
}

void ToggleMouse() {
    DWORD now = GetTickCount();
    if (now - g_dwLastToggleTick < 150) return;
    g_dwLastToggleTick = now;
    if (g_bMouseRunning) OnMouseStop(); else OnMouseStart();
}

// 主窗口过程
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hMainWnd = hwnd;

            // ========== 键盘区域 ==========
            g_hListBox = CreateWindow("LISTBOX", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
                                       10, 10, 250, 200, hwnd, (HMENU)ID_LIST_BOX, GetModuleHandle(NULL), NULL);
            CreateWindow("BUTTON", "编辑配置", WS_CHILD | WS_VISIBLE, 270, 10, 90, 30, hwnd, (HMENU)ID_BTN_EDIT_CFG, NULL, NULL);
            CreateWindow("BUTTON", "重新加载", WS_CHILD | WS_VISIBLE, 270, 50, 90, 30, hwnd, (HMENU)ID_BTN_RELOAD, NULL, NULL);
            CreateWindow("BUTTON", "开始键盘", WS_CHILD | WS_VISIBLE, 10, 220, 80, 30, hwnd, (HMENU)ID_BTN_START, NULL, NULL);
            CreateWindow("BUTTON", "停止键盘", WS_CHILD | WS_VISIBLE, 100, 220, 80, 30, hwnd, (HMENU)ID_BTN_STOP, NULL, NULL);
            CreateWindow("BUTTON", "循环执行", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 200, 220, 80, 30, hwnd, (HMENU)ID_CHK_LOOP, NULL, NULL);
            CreateWindow("STATIC", "使用说明：点击[编辑配置]修改按键序列和开关键，保存后点[重新加载]。按开关键开始/停止。",
                         WS_CHILD | WS_VISIBLE | SS_LEFT, 10, 270, 560, 50, hwnd, (HMENU)ID_STATIC_HINT, NULL, NULL);
            char hotkeyDisplay[128];
            GetKeyNameByVK(g_uHotKey, g_szHotKeyName);
            sprintf(hotkeyDisplay, "当前键盘热键: %s", g_szHotKeyName);
            CreateWindow("STATIC", hotkeyDisplay, WS_CHILD | WS_VISIBLE | SS_LEFT,
                         10, 320, 200, 20, hwnd, (HMENU)ID_STATIC_HOTKEY, NULL, NULL);

            // ========== 鼠标区域（右侧） ==========
            // 分组框
            CreateWindow("BUTTON", "鼠标连点", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                         370, 10, 220, 170, hwnd, NULL, GetModuleHandle(NULL), NULL);

            // 点击类型
            CreateWindow("STATIC", "点击类型:", WS_CHILD | WS_VISIBLE | SS_LEFT, 385, 35, 80, 20, hwnd, NULL, NULL, NULL);
            g_hComboMouseType = CreateWindow("COMBOBOX", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                             470, 33, 100, 100, hwnd, (HMENU)ID_COMBO_MOUSE_TYPE, GetModuleHandle(NULL), NULL);
            SendMessage(g_hComboMouseType, CB_ADDSTRING, 0, (LPARAM)"左键");
            SendMessage(g_hComboMouseType, CB_ADDSTRING, 0, (LPARAM)"右键");
            SendMessage(g_hComboMouseType, CB_ADDSTRING, 0, (LPARAM)"中键");
            SendMessage(g_hComboMouseType, CB_SETCURSEL, g_mouseClickType, 0);

            // 速度模式
            CreateWindow("STATIC", "速度模式:", WS_CHILD | WS_VISIBLE | SS_LEFT, 385, 65, 80, 20, hwnd, NULL, NULL, NULL);
            g_hComboMouseSpeed = CreateWindow("COMBOBOX", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                              470, 63, 100, 100, hwnd, (HMENU)ID_COMBO_MOUSE_SPEED, GetModuleHandle(NULL), NULL);
            SendMessage(g_hComboMouseSpeed, CB_ADDSTRING, 0, (LPARAM)"极速(10ms)");
            SendMessage(g_hComboMouseSpeed, CB_ADDSTRING, 0, (LPARAM)"高效(100ms)");
            SendMessage(g_hComboMouseSpeed, CB_ADDSTRING, 0, (LPARAM)"普通(500ms)");
            SendMessage(g_hComboMouseSpeed, CB_ADDSTRING, 0, (LPARAM)"自定义");
            SendMessage(g_hComboMouseSpeed, CB_SETCURSEL, 1, 0); // 默认高效

            // 手动输入框
            CreateWindow("STATIC", "手动(ms):", WS_CHILD | WS_VISIBLE | SS_LEFT, 385, 95, 80, 20, hwnd, NULL, NULL, NULL);
            g_hEditMouseDelay = CreateWindow("EDIT", "100", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
                                             470, 93, 80, 22, hwnd, (HMENU)ID_EDIT_MOUSE_DELAY, NULL, NULL);
            EnableWindow(g_hEditMouseDelay, FALSE); // 初始禁用

            // 鼠标按钮
            g_hBtnMouseStart = CreateWindow("BUTTON", "开始鼠标", WS_CHILD | WS_VISIBLE,
                                            385, 125, 80, 25, hwnd, (HMENU)ID_BTN_MOUSE_START, NULL, NULL);
            g_hBtnMouseStop = CreateWindow("BUTTON", "停止鼠标", WS_CHILD | WS_VISIBLE,
                                           475, 125, 80, 25, hwnd, (HMENU)ID_BTN_MOUSE_STOP, NULL, NULL);
            EnableWindow(g_hBtnMouseStop, FALSE);

            // 鼠标热键显示（合并为一行）
            char mouseHotkeyDisplay[128];
            GetKeyNameByVK(g_uMouseHotKey, g_szMouseHotKeyName);
            sprintf(mouseHotkeyDisplay, "当前鼠标热键: %s", g_szMouseHotKeyName);
            g_hStaticMouseHotkey = CreateWindow("STATIC", mouseHotkeyDisplay, WS_CHILD | WS_VISIBLE | SS_LEFT,
                                    385, 155, 200, 20, hwnd, (HMENU)ID_STATIC_MOUSE_HOTKEY, NULL, NULL);

            EnableWindow(GetDlgItem(hwnd, ID_BTN_STOP), FALSE);
            // 签名：底部居中，灰色文字
            CreateWindow("STATIC", "by 老坑同志",  WS_CHILD | WS_VISIBLE | SS_CENTER,
                        200, 360, 200, 20, hwnd, (HMENU)ID_STATIC_SIGNATURE, GetModuleHandle(NULL), NULL);
            GetConfigPath();
            // 安装低级键盘钩子监听开关键，游戏/网页独占键盘时也能可靠开始/停止
            g_hKeyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandle(NULL), 0);
            LoadConfig();

            // 注册键盘热键（ID 1，仅钩子安装失败时作为后备）
            RegisterHotKeyCtrl();

            if (!IsAdmin()) {
                MessageBox(hwnd, "建议以管理员权限运行此程序，否则某些游戏可能无法接收模拟按键。\n\n"
                                 "可以右键点击 exe -> 以管理员身份运行。", "提示", MB_OK | MB_ICONINFORMATION);
            }
            break;
        }
        case WM_APP_KEYBOARD_DONE: {
            if (g_hThread) {
                WaitForSingleObject(g_hThread, 1000);
                CloseHandle(g_hThread);
                g_hThread = NULL;
            }
            EnableWindow(GetDlgItem(hwnd, ID_BTN_START), TRUE);
            EnableWindow(GetDlgItem(hwnd, ID_BTN_STOP), FALSE);
            break;
        }
        case WM_APP_TOGGLE_KEYBOARD:
            ToggleKeyboard();
            break;
        case WM_APP_TOGGLE_MOUSE:
            ToggleMouse();
            break;
        case WM_HOTKEY: {
            // 忽略模拟按键自己触发的热键（序列里含开关键时会导致反复开始/停止）
            if (g_dwInjectHotKeyTick != 0 && GetTickCount() - g_dwInjectHotKeyTick < 200) break;
            if (wParam == 1) ToggleKeyboard();
            else if (wParam == 2) ToggleMouse();
            break;
        }
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case ID_BTN_EDIT_CFG: EditConfigFile(); break;
                case ID_BTN_RELOAD:   LoadConfig(); break;
                case ID_BTN_START:    OnStart(); break;
                case ID_BTN_STOP:     OnStop(); break;
                case ID_BTN_MOUSE_START: OnMouseStart(); break;
                case ID_BTN_MOUSE_STOP:  OnMouseStop(); break;
                case ID_COMBO_MOUSE_TYPE:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        g_mouseClickType = SendMessage(g_hComboMouseType, CB_GETCURSEL, 0, 0);
                    }
                    break;
                case ID_COMBO_MOUSE_SPEED:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        int sel = SendMessage(g_hComboMouseSpeed, CB_GETCURSEL, 0, 0);
                        if (sel == 0) g_mouseDelay = 10;
                        else if (sel == 1) g_mouseDelay = 100;
                        else if (sel == 2) g_mouseDelay = 500;
                        else if (sel == 3) {
                            EnableWindow(g_hEditMouseDelay, TRUE);
                            char buf[16];
                            GetWindowText(g_hEditMouseDelay, buf, sizeof(buf));
                            int val = atoi(buf);
                            if (val > 0) g_mouseDelay = val;
                        } else {
                            EnableWindow(g_hEditMouseDelay, FALSE);
                        }
                    }
                    break;
                case ID_EDIT_MOUSE_DELAY:
                    if (HIWORD(wParam) == EN_CHANGE) {
                        char buf[16];
                        GetWindowText(g_hEditMouseDelay, buf, sizeof(buf));
                        int val = atoi(buf);
                        if (val > 0) g_mouseDelay = val;
                        // 自动将速度模式设为“自定义”
                        SendMessage(g_hComboMouseSpeed, CB_SETCURSEL, 3, 0);
                        EnableWindow(g_hEditMouseDelay, TRUE);
                    }
                    break;
            }
            break;
        
        case WM_CTLCOLORSTATIC:
            {
                HWND hStatic = (HWND)lParam;
                if (GetDlgCtrlID(hStatic) == ID_STATIC_SIGNATURE) {
                    SetTextColor((HDC)wParam, RGB(128, 128, 128)); // 灰色
                    SetBkMode((HDC)wParam, TRANSPARENT);           // 背景透明
                    return (LRESULT)GetStockObject(NULL_BRUSH);    // 返回透明画刷
                }
                break; // 其他静态控件使用默认颜色
            }
            
        case WM_DESTROY:
            OnStop();
            if (g_hThread) {
                WaitForSingleObject(g_hThread, 2000);
                CloseHandle(g_hThread);
                g_hThread = NULL;
            }
            OnMouseStop();
            if (g_hKeyboardHook) {
                UnhookWindowsHookEx(g_hKeyboardHook);
                g_hKeyboardHook = NULL;
            }
            UnregisterHotKeyCtrl();
            UnregisterHotKey(hwnd, 2);
            FreeKeyList();
            PostQuitMessage(0);
            break;
        default:
            return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    WNDCLASS wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW+1);
    wc.lpszClassName = "AutoClickerClass";
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(1));
    RegisterClass(&wc);

    HWND hwnd = CreateWindow("AutoClickerClass", "自动按键器 - 键盘+鼠标连点",
                             WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME,
                             CW_USEDEFAULT, CW_USEDEFAULT, 600, 420,
                             NULL, NULL, hInstance, NULL);
    if (!hwnd) return 0;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}
