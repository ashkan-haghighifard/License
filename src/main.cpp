#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include "resource.h"
#include "server_db.h"
#include "discovery.h"
#include "generate.h"
#include "activate.h"
#include "transfer.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

HWND g_hList, g_hEditStartIp, g_hEditEndIp, g_hEditGasUnits, g_hEditSteamUnits, g_hStatus, g_hWnd;

/* ---------------------------------------------------------- */
/* کمکی: متن وضعیت زیر پنجره */
static void SetStatus(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    _vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    buf[sizeof(buf) - 1] = '\0';
    SetWindowText(g_hStatus, buf);
}

/* ---------------------------------------------------------- */
static const char* OriginText(RecordOrigin o) {
    switch (o) {
        case ORIGIN_DISCOVERED: return "Discovered";
        case ORIGIN_EXPECTED:   return "Expected";
        default:                return "Unverified";
    }
}

static const char* OnlineText(OnlineState s) {
    switch (s) {
        case ONLINE_YES: return "Online";
        case ONLINE_NO:  return "Offline";
        default:         return "Unknown";
    }
}

static void RefreshListView() {
    ListView_DeleteAllItems(g_hList);
    for (int i = 0; i < g_serverCount; i++) {
        ServerRecord* r = &g_servers[i];

        LVITEM item;
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.iSubItem = COL_HOSTNAME;
        item.pszText = r->hostname;
        ListView_InsertItem(g_hList, &item);

        ListView_SetItemText(g_hList, i, COL_IP1, r->ip1);
        ListView_SetItemText(g_hList, i, COL_MAC1, r->mac1);
        ListView_SetItemText(g_hList, i, COL_IP2, r->ip2);
        ListView_SetItemText(g_hList, i, COL_MAC2, r->mac2);
        ListView_SetItemText(g_hList, i, COL_TYPE, r->serverType);
        ListView_SetItemText(g_hList, i, COL_UNIT, r->unitLabel);

        char statusBuf[64];
        _snprintf(statusBuf, sizeof(statusBuf), "%s / %s", OriginText(r->origin), OnlineText(r->online));
        statusBuf[sizeof(statusBuf) - 1] = '\0';
        ListView_SetItemText(g_hList, i, COL_STATUS, statusBuf);

        ListView_SetItemText(g_hList, i, COL_SIGNATURE, r->signature);
    }
}

/* ایندکس‌های انتخاب‌شده در لیست را برمی‌گرداند */
static int GetSelectedIndexes(int* outArr, int maxOut) {
    int count = 0;
    int idx = -1;
    while ((idx = ListView_GetNextItem(g_hList, idx, LVNI_SELECTED)) != -1 && count < maxOut) {
        outArr[count++] = idx;
    }
    return count;
}

/* ---------------------------------------------------------- */
/*
  طبق مستند بند 5: این الگوی نام‌گذاری صرفا نمونه‌ی ارائه‌شده برای دو
  واحد گازی اول است و طبق تاکید خود مستند ("نباید بدون تایید برای تمام
  نیروگاه‌ها تعمیم داده شود") نباید قطعی فرض شود. این تابع فقط یک پیاده‌سازی
  اولیه/قابل‌تغییر از همان الگو است تا وقتی الگوی رسمی و کامل (برای بخار،
  ES، SU، OT) تایید شود.
*/
static void BuildPlantServers(int gasUnits, int steamUnits) {
    for (int u = 1; u <= gasUnits; u++) {
        char letter = (char)('A' + (u - 1)); /* فقط فرض نمونه، قابل تغییر */

        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        _snprintf(rec.hostname, sizeof(rec.hostname), "T0%dP1%c", u, letter);
        _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.12.%d", u);
        _snprintf(rec.ip2, sizeof(rec.ip2), "192.168.1.%d", 150 + u);
        _snprintf(rec.serverType, sizeof(rec.serverType), "PU");
        _snprintf(rec.unitLabel, sizeof(rec.unitLabel), "Gas-%d", u);
        rec.origin = ORIGIN_UNVERIFIED; /* صرفا طرح اولیه، هنوز هیچ تاییدی ندارد */
        rec.online = ONLINE_UNKNOWN;

        if (!ServerDb_IsDuplicateHostname(rec.hostname)) {
            ServerDb_Add(&rec);
        }
    }

    /* الگوی بخار هنوز طبق مستند نامشخص است - اینجا فقط جای نگه‌دار گذاشته
       می‌شود تا وقتی الگوی دقیق مشخص شود، بدون اینکه چیزی به کاربر حدسی
       نمایش داده شود. */
    (void)steamUnits;
}

/* ---------------------------------------------------------- */
static void OnBtnBuildPlant() {
    char buf[16];
    GetWindowText(g_hEditGasUnits, buf, sizeof(buf));
    int gasUnits = atoi(buf);
    GetWindowText(g_hEditSteamUnits, buf, sizeof(buf));
    int steamUnits = atoi(buf);

    if (gasUnits < 0 || gasUnits > 50 || steamUnits < 0 || steamUnits > 50) {
        MessageBox(g_hWnd, "تعداد واحد نامعتبر است.", "خطا", MB_ICONERROR);
        return;
    }

    BuildPlantServers(gasUnits, steamUnits);
    RefreshListView();
    SetStatus("Plant structure built: %d gas unit(s), steam naming pending confirmation.", gasUnits);
}

static void OnBtnImportHost() {
    char path[MAX_PATH] = "";
    OPENFILENAME ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "Host Files\0*.*\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

    if (!GetOpenFileName(&ofn)) return;

    int n = Discovery_ImportHostsFile(path);
    if (n < 0) {
        MessageBox(g_hWnd, "خطا در باز کردن فایل Host.", "خطا", MB_ICONERROR);
        return;
    }
    RefreshListView();
    SetStatus("Imported %d record(s) from host file (Origin=Expected).", n);
}

static void ProgressCB(const char* ip, int done, int total) {
    SetStatus("Scanning %s  (%d/%d)...", ip, done + 1, total);
}

static void OnBtnGet() {
    char startIp[32], endIp[32];
    GetWindowText(g_hEditStartIp, startIp, sizeof(startIp));
    GetWindowText(g_hEditEndIp, endIp, sizeof(endIp));

    if (!startIp[0] || !endIp[0]) {
        MessageBox(g_hWnd, "رنج IP شروع و پایان را وارد کنید.", "خطا", MB_ICONERROR);
        return;
    }

    SetStatus("Starting network discovery...");
    int found = Discovery_PingSweep(startIp, endIp, 300, ProgressCB);
    if (found < 0) {
        MessageBox(g_hWnd, "رنج IP نامعتبر یا خیلی بزرگ است.", "خطا", MB_ICONERROR);
        return;
    }
    RefreshListView();
    SetStatus("Discovery finished. %d server(s) online/updated.", found);
}

static void OnBtnGenerate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) {
        MessageBox(g_hWnd, "حداقل یک سرور را از لیست انتخاب کنید.", "توجه", MB_ICONWARNING);
        return;
    }

    for (int i = 0; i < count; i++) {
        char sig[SIGNATURE_LEN + 1];
        if (Generate_UniqueSignature(sig, sizeof(sig))) {
            strncpy(g_servers[sel[i]].signature, sig, sizeof(g_servers[sel[i]].signature) - 1);
        }
    }
    RefreshListView();
    SetStatus("Generated signature for %d server(s).", count);
}

static void OnBtnActivate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) {
        MessageBox(g_hWnd, "حداقل یک سرور را انتخاب کنید (باید Signature داشته باشد).", "توجه", MB_ICONWARNING);
        return;
    }

    char path[MAX_PATH] = "txp.lic";
    OPENFILENAME ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "License File (*.lic)\0*.lic\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.lpstrDefExt = "lic";
    ofn.Flags = OFN_OVERWRITEPROMPT;

    if (!GetSaveFileName(&ofn)) return;

    if (Activate_WriteLicenseFile(path, sel, count)) {
        SetStatus("txp.lic written to %s (%d record(s)).", path, count);
    } else {
        MessageBox(g_hWnd, "نوشتن فایل لایسنس ناموفق بود.", "خطا", MB_ICONERROR);
    }
}

static void OnBtnTransfer() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count != 1) {
        MessageBox(g_hWnd, "دقیقا یک سرور را برای Transfer انتخاب کنید.", "توجه", MB_ICONWARNING);
        return;
    }
    ServerRecord* rec = &g_servers[sel[0]];
    if (!rec->signature[0]) {
        MessageBox(g_hWnd, "ابتدا برای این سرور Signature تولید کنید (GENERATE).", "توجه", MB_ICONWARNING);
        return;
    }

    char bashPath[MAX_PATH] = "";
    OPENFILENAME ofnIn;
    memset(&ofnIn, 0, sizeof(ofnIn));
    ofnIn.lStructSize = sizeof(ofnIn);
    ofnIn.hwndOwner = g_hWnd;
    ofnIn.lpstrFilter = "Bash Files (*.sh)\0*.sh\0All Files\0*.*\0";
    ofnIn.lpstrFile = bashPath;
    ofnIn.nMaxFile = sizeof(bashPath);
    ofnIn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileName(&ofnIn)) return;

    char outPath[MAX_PATH];
    strncpy(outPath, bashPath, sizeof(outPath) - 1);
    outPath[sizeof(outPath) - 1] = '\0';

    OPENFILENAME ofnOut;
    memset(&ofnOut, 0, sizeof(ofnOut));
    ofnOut.lStructSize = sizeof(ofnOut);
    ofnOut.hwndOwner = g_hWnd;
    ofnOut.lpstrFilter = "Bash Files (*.sh)\0*.sh\0All Files\0*.*\0";
    ofnOut.lpstrFile = outPath;
    ofnOut.nMaxFile = sizeof(outPath);
    ofnOut.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileName(&ofnOut)) return;

    TransferValues vals;
    memset(&vals, 0, sizeof(vals));
    strncpy(vals.hostname, rec->hostname, sizeof(vals.hostname) - 1);
    strncpy(vals.mac1, rec->mac1, sizeof(vals.mac1) - 1);
    strncpy(vals.mac2, rec->mac2, sizeof(vals.mac2) - 1);
    strncpy(vals.signature, rec->signature, sizeof(vals.signature) - 1);

    TransferResult result;
    memset(&result, 0, sizeof(result));

    if (Transfer_ApplyToBashFile(bashPath, outPath, &vals, &result)) {
        char msg[512];
        _snprintf(msg, sizeof(msg),
                  "عملیات موفق بود.\r\nخطوط تغییریافته: %d\r\nبک‌آپ: %s",
                  result.linesChanged, result.backupPath);
        msg[sizeof(msg) - 1] = '\0';
        MessageBox(g_hWnd, msg, "Transfer", MB_ICONINFORMATION);
        SetStatus("Transfer complete: %d line(s) changed.", result.linesChanged);
    } else {
        MessageBox(g_hWnd, "جایگذاری در فایل Bash ناموفق بود.", "خطا", MB_ICONERROR);
    }
}

/* ---------------------------------------------------------- */
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            CreateWindow("STATIC", "Gas Units:", WS_VISIBLE | WS_CHILD,
                         10, 10, 70, 20, hwnd, NULL, NULL, NULL);
            g_hEditGasUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER,
                         85, 10, 40, 20, hwnd, (HMENU)IDC_EDIT_GASUNITS, NULL, NULL);

            CreateWindow("STATIC", "Steam Units:", WS_VISIBLE | WS_CHILD,
                         135, 10, 70, 20, hwnd, NULL, NULL, NULL);
            g_hEditSteamUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER,
                         210, 10, 40, 20, hwnd, (HMENU)IDC_EDIT_STEAMUNITS, NULL, NULL);

            CreateWindow("BUTTON", "Build Plant Structure", WS_VISIBLE | WS_CHILD,
                         260, 8, 160, 24, hwnd, (HMENU)IDC_BTN_BUILDPLANT, NULL, NULL);

            CreateWindow("BUTTON", "Import Host File", WS_VISIBLE | WS_CHILD,
                         430, 8, 130, 24, hwnd, (HMENU)IDC_BTN_IMPORTHOST, NULL, NULL);

            CreateWindow("STATIC", "Start IP:", WS_VISIBLE | WS_CHILD,
                         10, 40, 60, 20, hwnd, NULL, NULL, NULL);
            g_hEditStartIp = CreateWindow("EDIT", "192.168.1.1", WS_VISIBLE | WS_CHILD | WS_BORDER,
                         75, 40, 110, 20, hwnd, (HMENU)IDC_EDIT_STARTIP, NULL, NULL);

            CreateWindow("STATIC", "End IP:", WS_VISIBLE | WS_CHILD,
                         195, 40, 50, 20, hwnd, NULL, NULL, NULL);
            g_hEditEndIp = CreateWindow("EDIT", "192.168.1.254", WS_VISIBLE | WS_CHILD | WS_BORDER,
                         250, 40, 110, 20, hwnd, (HMENU)IDC_EDIT_ENDIP, NULL, NULL);

            CreateWindow("BUTTON", "GET", WS_VISIBLE | WS_CHILD,
                         10, 70, 140, 30, hwnd, (HMENU)IDC_BTN_GET, NULL, NULL);
            CreateWindow("BUTTON", "GENERATE", WS_VISIBLE | WS_CHILD,
                         160, 70, 140, 30, hwnd, (HMENU)IDC_BTN_GENERATE, NULL, NULL);
            CreateWindow("BUTTON", "ACTIVATE", WS_VISIBLE | WS_CHILD,
                         310, 70, 140, 30, hwnd, (HMENU)IDC_BTN_ACTIVATE, NULL, NULL);
            CreateWindow("BUTTON", "TRANSFER", WS_VISIBLE | WS_CHILD,
                         460, 70, 140, 30, hwnd, (HMENU)IDC_BTN_TRANSFER, NULL, NULL);

            g_hList = CreateWindow(WC_LISTVIEW, "", WS_VISIBLE | WS_CHILD | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS,
                         10, 110, 860, 400, hwnd, (HMENU)IDC_LIST_SERVERS, NULL, NULL);
            ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

            const char* cols[] = {"Hostname", "IP 1", "MAC 1", "IP 2", "MAC 2", "Type", "Unit", "Status", "Signature"};
            int widths[] = {100, 100, 110, 100, 110, 50, 70, 120, 200};
            for (int i = 0; i < 9; i++) {
                LVCOLUMN col;
                memset(&col, 0, sizeof(col));
                col.mask = LVCF_TEXT | LVCF_WIDTH;
                col.pszText = (LPSTR)cols[i];
                col.cx = widths[i];
                ListView_InsertColumn(g_hList, i, &col);
            }

            g_hStatus = CreateWindow("STATIC", "Ready.", WS_VISIBLE | WS_CHILD | SS_SUNKEN,
                         10, 520, 860, 20, hwnd, (HMENU)IDC_STATUS_BAR, NULL, NULL);
            return 0;
        }

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDC_BTN_BUILDPLANT: OnBtnBuildPlant(); break;
                case IDC_BTN_IMPORTHOST: OnBtnImportHost(); break;
                case IDC_BTN_GET:        OnBtnGet(); break;
                case IDC_BTN_GENERATE:   OnBtnGenerate(); break;
                case IDC_BTN_ACTIVATE:   OnBtnActivate(); break;
                case IDC_BTN_TRANSFER:   OnBtnTransfer(); break;
            }
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmdLine, int nShow) {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa); /* لازم برای inet_addr/gethostbyaddr در discovery.cpp */

    ServerDb_Clear();

    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "T2000MainWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClass(&wc);

    g_hWnd = CreateWindow("T2000MainWnd", "T2000 License Localization - Main Control Panel",
                           WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           900, 600, NULL, NULL, hInst, NULL);
    ShowWindow(g_hWnd, nShow);
    UpdateWindow(g_hWnd);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    WSACleanup();
    return 0;
}
