#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include "resource.h"
#include "server_db.h"
#include "discovery.h"
#include "generate.h"
#include "activate.h"
#include "transfer.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")

/* ===================== متغیرهای سراسری ===================== */

HWND g_hWnd, g_hTab, g_hList, g_hStatus, g_hLogo;

HWND g_hEditGasUnits, g_hEditSteamUnits, g_hBtnBuildPlant;
HWND g_hChkManualCount, g_hEditEs, g_hEditS7, g_hEditSu, g_hEditPu;
HWND g_hChkPlantNet, g_hChkTermNet;
HWND g_hEditPlantStart, g_hEditPlantEnd, g_hEditTermStart, g_hEditTermEnd;
HWND g_hBtnImportHost, g_hBtnImportCsv, g_hBtnVerifyHosts;
HWND g_hBtnGet, g_hBtnPause, g_hBtnResume, g_hBtnStop;

HWND g_hBtnGenerate, g_hBtnActivate, g_hBtnBuildLicense;

HWND g_tab1Controls[32]; int g_tab1Count = 0;
HWND g_tab2Controls[32]; int g_tab2Count = 0;

HANDLE g_hScanThread = NULL;
volatile LONG g_scanPaused = 0;
volatile LONG g_scanStop = 0;
volatile LONG g_scanRunning = 0;

#define WM_SCAN_PROGRESS (WM_APP + 1)
#define WM_SCAN_DONE     (WM_APP + 2)

/* ---------------------------------------------------------- */
static void SetStatus(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    _vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    buf[sizeof(buf) - 1] = '\0';
    SetWindowText(g_hStatus, buf);
}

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

static int GetSelectedIndexes(int* outArr, int maxOut) {
    int count = 0, idx = -1;
    while ((idx = ListView_GetNextItem(g_hList, idx, LVNI_SELECTED)) != -1 && count < maxOut)
        outArr[count++] = idx;
    return count;
}

/* ===================== Plant Builder ===================== */
/*
  طبق گفته‌ی کاربر: هر واحد گازی یک PU دارد، هر واحد بخار دو PU دارد.
  شبکه در نهایت یک ES، یک S7، و یک جفت (۲ عدد) SU دارد - صرف‌نظر از تعداد واحدها.
  این فقط ساختار اولیه است (هنوز الگوی دقیق بخار/ES/SU/OT طبق خود مستند پروژه
  قطعی نیست) - Origin=Unverified می‌ماند تا با اسکن واقعی تایید شود.
*/
static void BuildPlantServers(int gasUnits, int steamUnits,
                               int manualEs, int manualS7, int manualSu, int manualPu,
                               BOOL useManual) {
    int puIndex = 0;

    if (!useManual) {
        for (int u = 1; u <= gasUnits; u++) {
            char letter = (char)('A' + (puIndex % 26));
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            _snprintf(rec.hostname, sizeof(rec.hostname), "T0%dP%d%c", 1, u, letter);
            _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.12.%d", ++puIndex);
            _snprintf(rec.ip2, sizeof(rec.ip2), "192.168.1.%d", 150 + puIndex);
            strcpy(rec.serverType, "PU");
            _snprintf(rec.unitLabel, sizeof(rec.unitLabel), "Gas-%d", u);
            rec.origin = ORIGIN_UNVERIFIED;
            if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
        }
        for (int u = 1; u <= steamUnits; u++) {
            for (int p = 0; p < 2; p++) { /* هر واحد بخار = ۲ عدد PU */
                char letter = (char)('A' + (puIndex % 26));
                ServerRecord rec;
                memset(&rec, 0, sizeof(rec));
                _snprintf(rec.hostname, sizeof(rec.hostname), "T0%dS%d%c", 1, u, letter);
                _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.12.%d", ++puIndex);
                _snprintf(rec.ip2, sizeof(rec.ip2), "192.168.1.%d", 150 + puIndex);
                strcpy(rec.serverType, "PU");
                _snprintf(rec.unitLabel, sizeof(rec.unitLabel), "Steam-%d", u);
                rec.origin = ORIGIN_UNVERIFIED;
                if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
            }
        }
        manualEs = 1; manualS7 = 1; manualSu = 2; manualPu = 0; /* ثابت، طبق گفته کاربر */
    }

    struct { const char* type; int count; } fixedParts[] = {
        {"ES", manualEs}, {"S7", manualS7}, {"SU", manualSu}
    };
    for (int f = 0; f < 3; f++) {
        for (int n = 1; n <= fixedParts[f].count; n++) {
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            _snprintf(rec.hostname, sizeof(rec.hostname), "T01%s%d", fixedParts[f].type, n);
            strcpy(rec.serverType, fixedParts[f].type);
            rec.origin = ORIGIN_UNVERIFIED;
            if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
        }
    }

    if (useManual && manualPu > 0) {
        for (int n = 1; n <= manualPu; n++) {
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            _snprintf(rec.hostname, sizeof(rec.hostname), "T01PU%d", n);
            strcpy(rec.serverType, "PU");
            rec.origin = ORIGIN_UNVERIFIED;
            if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
        }
    }
}

/* ===================== Scan Thread ===================== */

typedef struct {
    char plantStart[32], plantEnd[32];
    char termStart[32], termEnd[32];
    BOOL scanPlant, scanTerm;
    BOOL verifyOnly;
} ScanJob;

static ScanJob g_scanJob;

static void ProgressCB(const char* ip, int done, int total) {
    char* ipCopy = (char*)LocalAlloc(LPTR, 32);
    if (ipCopy) strncpy(ipCopy, ip, 31);
    PostMessage(g_hWnd, WM_SCAN_PROGRESS, (WPARAM)done, (LPARAM)ipCopy);
}

static DWORD WINAPI ScanThreadProc(LPVOID param) {
    ScanJob* job = (ScanJob*)param;
    int found = 0;

    if (job->verifyOnly) {
        found += Discovery_VerifyImportedHosts(300, ProgressCB, &g_scanPaused, &g_scanStop);
    } else {
        if (job->scanTerm && !g_scanStop) {
            int r = Discovery_PingSweep(job->termStart, job->termEnd, 250, ProgressCB, &g_scanPaused, &g_scanStop);
            if (r > 0) found += r;
        }
        if (job->scanPlant && !g_scanStop) {
            int r = Discovery_PingSweep(job->plantStart, job->plantEnd, 250, ProgressCB, &g_scanPaused, &g_scanStop);
            if (r > 0) found += r;
        }
    }

    PostMessage(g_hWnd, WM_SCAN_DONE, (WPARAM)found, 0);
    return 0;
}

static void StartScan(BOOL verifyOnly) {
    if (g_scanRunning) {
        MessageBox(g_hWnd, "یک اسکن در حال اجراست.", "توجه", MB_ICONINFORMATION);
        return;
    }

    g_scanJob.verifyOnly = verifyOnly;
    g_scanJob.scanPlant = (SendMessage(g_hChkPlantNet, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_scanJob.scanTerm  = (SendMessage(g_hChkTermNet, BM_GETCHECK, 0, 0) == BST_CHECKED);
    GetWindowText(g_hEditPlantStart, g_scanJob.plantStart, sizeof(g_scanJob.plantStart));
    GetWindowText(g_hEditPlantEnd, g_scanJob.plantEnd, sizeof(g_scanJob.plantEnd));
    GetWindowText(g_hEditTermStart, g_scanJob.termStart, sizeof(g_scanJob.termStart));
    GetWindowText(g_hEditTermEnd, g_scanJob.termEnd, sizeof(g_scanJob.termEnd));

    if (!verifyOnly && !g_scanJob.scanPlant && !g_scanJob.scanTerm) {
        MessageBox(g_hWnd, "حداقل یکی از شبکه‌های Plant یا Terminal را فعال کنید.", "توجه", MB_ICONWARNING);
        return;
    }

    g_scanPaused = 0;
    g_scanStop = 0;
    g_scanRunning = 1;
    SetStatus("Scanning...");
    EnableWindow(g_hBtnGet, FALSE);
    EnableWindow(g_hBtnVerifyHosts, FALSE);

    g_hScanThread = CreateThread(NULL, 0, ScanThreadProc, &g_scanJob, 0, NULL);
}

/* ===================== Button Handlers ===================== */

static void OnBtnBuildPlant() {
    char buf[16];
    GetWindowText(g_hEditGasUnits, buf, sizeof(buf));
    int gasUnits = atoi(buf);
    GetWindowText(g_hEditSteamUnits, buf, sizeof(buf));
    int steamUnits = atoi(buf);

    BOOL manual = (SendMessage(g_hChkManualCount, BM_GETCHECK, 0, 0) == BST_CHECKED);
    int es = 1, s7 = 1, su = 2, pu = 0;
    if (manual) {
        GetWindowText(g_hEditEs, buf, sizeof(buf)); es = atoi(buf);
        GetWindowText(g_hEditS7, buf, sizeof(buf)); s7 = atoi(buf);
        GetWindowText(g_hEditSu, buf, sizeof(buf)); su = atoi(buf);
        GetWindowText(g_hEditPu, buf, sizeof(buf)); pu = atoi(buf);
    }

    if (gasUnits < 0 || gasUnits > 50 || steamUnits < 0 || steamUnits > 50) {
        MessageBox(g_hWnd, "تعداد واحد نامعتبر است.", "خطا", MB_ICONERROR);
        return;
    }

    BuildPlantServers(gasUnits, steamUnits, es, s7, su, pu, manual);
    RefreshListView();
    SetStatus("Plant structure built (template - not yet network-verified).");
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
    if (n < 0) { MessageBox(g_hWnd, "خطا در باز کردن فایل Host.", "خطا", MB_ICONERROR); return; }
    RefreshListView();
    SetStatus("Imported %d record(s) from host file (Origin=Expected).", n);
}

static void OnBtnImportCsv() {
    char path[MAX_PATH] = "";
    OPENFILENAME ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "CSV Files (*.csv)\0*.csv\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileName(&ofn)) return;

    int n = Discovery_ImportCsvFile(path);
    if (n < 0) { MessageBox(g_hWnd, "خطا در باز کردن فایل CSV.", "خطا", MB_ICONERROR); return; }
    RefreshListView();
    SetStatus("Imported %d record(s) from CSV (Origin=Expected). Note: real .xlsx must be saved as CSV first.", n);
}

static void OnBtnGenerate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) { MessageBox(g_hWnd, "حداقل یک سرور را از لیست انتخاب کنید.", "توجه", MB_ICONWARNING); return; }

    for (int i = 0; i < count; i++) {
        char sig[SIGNATURE_LEN + 1];
        if (Generate_UniqueSignature(sig, sizeof(sig)))
            strncpy(g_servers[sel[i]].signature, sig, sizeof(g_servers[sel[i]].signature) - 1);
    }
    RefreshListView();
    SetStatus("Generated signature for %d server(s).", count);
}

static void OnBtnActivate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) { MessageBox(g_hWnd, "حداقل یک سرور را انتخاب کنید.", "توجه", MB_ICONWARNING); return; }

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

    if (Activate_WriteLicenseFile(path, sel, count))
        SetStatus("License file written to %s (%d record(s)).", path, count);
    else
        MessageBox(g_hWnd, "نوشتن فایل لایسنس ناموفق بود.", "خطا", MB_ICONERROR);
}

static void OnBtnBuildLicense() { /* قبلا TRANSFER */
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count != 1) { MessageBox(g_hWnd, "دقیقا یک سرور را انتخاب کنید.", "توجه", MB_ICONWARNING); return; }
    ServerRecord* rec = &g_servers[sel[0]];
    if (!rec->signature[0]) { MessageBox(g_hWnd, "ابتدا Signature تولید کنید (GENERATE).", "توجه", MB_ICONWARNING); return; }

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
        _snprintf(msg, sizeof(msg), "عملیات موفق بود.\r\nخطوط تغییریافته: %d\r\nبک‌آپ: %s",
                  result.linesChanged, result.backupPath);
        MessageBox(g_hWnd, msg, "Build License", MB_ICONINFORMATION);
        SetStatus("Build License complete: %d line(s) changed.", result.linesChanged);
    } else {
        MessageBox(g_hWnd, "جایگذاری ناموفق بود.", "خطا", MB_ICONERROR);
    }
}

static void OpenHelpFile() {
    char exePath[MAX_PATH];
    GetModuleFileName(NULL, exePath, sizeof(exePath));
    char* lastSlash = strrchr(exePath, '\\');
    if (lastSlash) *(lastSlash + 1) = '\0';
    char helpPath[MAX_PATH];
    _snprintf(helpPath, sizeof(helpPath), "%shelp.html", exePath);
    helpPath[sizeof(helpPath) - 1] = '\0';

    if (GetFileAttributes(helpPath) == INVALID_FILE_ATTRIBUTES) {
        MessageBox(g_hWnd, "فایل help.html کنار T2000.exe پیدا نشد.", "Help", MB_ICONWARNING);
        return;
    }
    ShellExecute(g_hWnd, "open", helpPath, NULL, NULL, SW_SHOWNORMAL);
}

/* ===================== Tab Switching ===================== */
static void ShowTab(int index) {
    for (int i = 0; i < g_tab1Count; i++) ShowWindow(g_tab1Controls[i], index == 0 ? SW_SHOW : SW_HIDE);
    for (int i = 0; i < g_tab2Count; i++) ShowWindow(g_tab2Controls[i], index == 1 ? SW_SHOW : SW_HIDE);
}

/* ===================== WndProc ===================== */

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HMENU hMenu = CreateMenu();
            HMENU hFileMenu = CreatePopupMenu();
            AppendMenu(hFileMenu, MF_STRING, IDM_FILE_SAVE, "Save Project");
            AppendMenu(hFileMenu, MF_SEPARATOR, 0, NULL);
            AppendMenu(hFileMenu, MF_STRING, IDM_FILE_EXIT, "Exit");
            AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hFileMenu, "File");

            HMENU hHelpMenu = CreatePopupMenu();
            AppendMenu(hHelpMenu, MF_STRING, IDM_HELP_TOPICS, "Help Topics");
            AppendMenu(hHelpMenu, MF_STRING, IDM_HELP_ABOUT, "About");
            AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hHelpMenu, "Help");
            SetMenu(hwnd, hMenu);

            g_hTab = CreateWindow(WC_TABCONTROL, "", WS_VISIBLE | WS_CHILD,
                         5, 5, 870, 24, hwnd, (HMENU)IDC_TAB_MAIN, NULL, NULL);
            TCITEM tie;
            memset(&tie, 0, sizeof(tie));
            tie.mask = TCIF_TEXT;
            tie.pszText = (LPSTR)"Network Discovery"; TabCtrl_InsertItem(g_hTab, 0, &tie);
            tie.pszText = (LPSTR)"Build License";     TabCtrl_InsertItem(g_hTab, 1, &tie);

            int y = 34;
            HWND h;

            h = CreateWindow("BUTTON", "Plant Configuration", WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
                         10, y, 420, 95, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;

            h = CreateWindow("STATIC", "Gas Units:", WS_VISIBLE | WS_CHILD, 20, y+20, 60, 18, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hEditGasUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER, 85, y+18, 40, 20, hwnd, (HMENU)IDC_EDIT_GASUNITS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditGasUnits;

            h = CreateWindow("STATIC", "Steam Units:", WS_VISIBLE | WS_CHILD, 135, y+20, 65, 18, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hEditSteamUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER, 205, y+18, 40, 20, hwnd, (HMENU)IDC_EDIT_STEAMUNITS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditSteamUnits;

            g_hChkManualCount = CreateWindow("BUTTON", "Manual server counts (ES/S7/SU/PU)", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
                         20, y+42, 260, 18, hwnd, (HMENU)IDC_CHK_MANUAL_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkManualCount;

            g_hEditEs = CreateWindow("EDIT", "1", WS_VISIBLE | WS_CHILD | WS_BORDER, 20, y+63, 30, 20, hwnd, (HMENU)IDC_EDIT_ES_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditEs;
            h = CreateWindow("STATIC", "ES", WS_VISIBLE | WS_CHILD, 52, y+66, 20, 16, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditS7 = CreateWindow("EDIT", "1", WS_VISIBLE | WS_CHILD | WS_BORDER, 90, y+63, 30, 20, hwnd, (HMENU)IDC_EDIT_S7_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditS7;
            h = CreateWindow("STATIC", "S7", WS_VISIBLE | WS_CHILD, 122, y+66, 20, 16, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditSu = CreateWindow("EDIT", "2", WS_VISIBLE | WS_CHILD | WS_BORDER, 160, y+63, 30, 20, hwnd, (HMENU)IDC_EDIT_SU_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditSu;
            h = CreateWindow("STATIC", "SU", WS_VISIBLE | WS_CHILD, 192, y+66, 20, 16, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditPu = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER, 230, y+63, 30, 20, hwnd, (HMENU)IDC_EDIT_PU_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditPu;
            h = CreateWindow("STATIC", "PU(extra)", WS_VISIBLE | WS_CHILD, 262, y+66, 55, 16, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;

            g_hBtnBuildPlant = CreateWindow("BUTTON", "Build Plant Structure", WS_VISIBLE | WS_CHILD, 330, y+60, 90, 24, hwnd, (HMENU)IDC_BTN_BUILDPLANT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnBuildPlant;

            h = CreateWindow("BUTTON", "Terminal Network (142.124.0.0/16)", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 440, y, 215, 95, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hChkTermNet = CreateWindow("BUTTON", "Enable scan", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 450, y+18, 90, 18, hwnd, (HMENU)IDC_CHK_NET_TERMINAL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkTermNet;
            h = CreateWindow("STATIC", "Start:", WS_VISIBLE | WS_CHILD, 450, y+42, 35, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditTermStart = CreateWindow("EDIT", "142.124.11.1", WS_VISIBLE | WS_CHILD | WS_BORDER, 485, y+40, 110, 20, hwnd, (HMENU)IDC_EDIT_TERM_START, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditTermStart;
            h = CreateWindow("STATIC", "End:", WS_VISIBLE | WS_CHILD, 450, y+65, 35, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditTermEnd = CreateWindow("EDIT", "142.124.15.20", WS_VISIBLE | WS_CHILD | WS_BORDER, 485, y+63, 110, 20, hwnd, (HMENU)IDC_EDIT_TERM_END, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditTermEnd;

            h = CreateWindow("BUTTON", "Plant Network (192.168.1.0/24)", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 665, y, 210, 95, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hChkPlantNet = CreateWindow("BUTTON", "Enable scan", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 675, y+18, 90, 18, hwnd, (HMENU)IDC_CHK_NET_PLANT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkPlantNet;
            h = CreateWindow("STATIC", "Start:", WS_VISIBLE | WS_CHILD, 675, y+42, 35, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditPlantStart = CreateWindow("EDIT", "192.168.1.100", WS_VISIBLE | WS_CHILD | WS_BORDER, 710, y+40, 110, 20, hwnd, (HMENU)IDC_EDIT_PLANT_START, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditPlantStart;
            h = CreateWindow("STATIC", "End:", WS_VISIBLE | WS_CHILD, 675, y+65, 35, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditPlantEnd = CreateWindow("EDIT", "192.168.1.200", WS_VISIBLE | WS_CHILD | WS_BORDER, 710, y+63, 110, 20, hwnd, (HMENU)IDC_EDIT_PLANT_END, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditPlantEnd;

            int y2 = y + 100;
            g_hBtnImportHost = CreateWindow("BUTTON", "Import Host File", WS_VISIBLE | WS_CHILD, 10, y2, 130, 26, hwnd, (HMENU)IDC_BTN_IMPORTHOST, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnImportHost;
            g_hBtnImportCsv = CreateWindow("BUTTON", "Import CSV (Excel)", WS_VISIBLE | WS_CHILD, 145, y2, 130, 26, hwnd, (HMENU)(IDC_BTN_IMPORTHOST+100), NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnImportCsv;
            g_hBtnVerifyHosts = CreateWindow("BUTTON", "Verify Imported Hosts Only", WS_VISIBLE | WS_CHILD, 280, y2, 170, 26, hwnd, (HMENU)IDC_BTN_VERIFYHOSTS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnVerifyHosts;

            g_hBtnGet = CreateWindow("BUTTON", "GET (Start Scan)", WS_VISIBLE | WS_CHILD, 460, y2, 110, 26, hwnd, (HMENU)IDC_BTN_GET, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnGet;
            g_hBtnPause = CreateWindow("BUTTON", "Pause", WS_VISIBLE | WS_CHILD, 575, y2, 70, 26, hwnd, (HMENU)IDC_BTN_PAUSE, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnPause;
            g_hBtnResume = CreateWindow("BUTTON", "Resume", WS_VISIBLE | WS_CHILD, 650, y2, 70, 26, hwnd, (HMENU)IDC_BTN_RESUME, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnResume;
            g_hBtnStop = CreateWindow("BUTTON", "Stop", WS_VISIBLE | WS_CHILD, 725, y2, 70, 26, hwnd, (HMENU)IDC_BTN_STOP, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnStop;

            g_hBtnGenerate = CreateWindow("BUTTON", "GENERATE", WS_CHILD, 10, y, 160, 32, hwnd, (HMENU)IDC_BTN_GENERATE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnGenerate;
            g_hBtnActivate = CreateWindow("BUTTON", "ACTIVATE", WS_CHILD, 10, y+40, 160, 32, hwnd, (HMENU)IDC_BTN_ACTIVATE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnActivate;
            g_hBtnBuildLicense = CreateWindow("BUTTON", "BUILD LICENSE", WS_CHILD, 10, y+80, 160, 32, hwnd, (HMENU)IDC_BTN_BUILDLICENSE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnBuildLicense;

            g_hLogo = CreateWindow("STATIC", "[ Logo ]", WS_CHILD | SS_CENTER | SS_SUNKEN,
                         700, y, 170, 90, hwnd, (HMENU)IDC_STATIC_LOGO, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hLogo;
            /* برای گذاشتن لوگوی واقعی: یک فایل logo.bmp (مثلا 150x90) کنار exe بگذارید
               و در WM_CREATE با LoadImage + STM_SETIMAGE روی g_hLogo تنظیم کنید. */

            ShowTab(0);

            int yList = y + 135;
            g_hList = CreateWindow(WC_LISTVIEW, "", WS_VISIBLE | WS_CHILD | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS,
                         10, yList, 865, 330, hwnd, (HMENU)IDC_LIST_SERVERS, NULL, NULL);
            ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            const char* cols[] = {"Hostname", "IP 1", "MAC 1", "IP 2", "MAC 2", "Type", "Unit", "Status", "Signature"};
            int widths[] = {95, 95, 105, 95, 105, 45, 65, 115, 190};
            for (int i = 0; i < 9; i++) {
                LVCOLUMN col; memset(&col, 0, sizeof(col));
                col.mask = LVCF_TEXT | LVCF_WIDTH;
                col.pszText = (LPSTR)cols[i]; col.cx = widths[i];
                ListView_InsertColumn(g_hList, i, &col);
            }

            g_hStatus = CreateWindow("STATIC", "Ready.", WS_VISIBLE | WS_CHILD | SS_SUNKEN, 10, yList + 335, 700, 20, hwnd, (HMENU)IDC_STATUS_BAR, NULL, NULL);
            CreateWindow("STATIC", "T2000 License Localization  |  developed by AHF", WS_VISIBLE | WS_CHILD | SS_RIGHT,
                         715, yList + 335, 160, 20, hwnd, NULL, NULL, NULL);
            return 0;
        }

        case WM_NOTIFY: {
            NMHDR* nm = (NMHDR*)lParam;
            if (nm->idFrom == IDC_TAB_MAIN && nm->code == TCN_SELCHANGE) {
                ShowTab(TabCtrl_GetCurSel(g_hTab));
            }
            if (nm->idFrom == IDC_LIST_SERVERS && nm->code == NM_CUSTOMDRAW) {
                LPNMLVCUSTOMDRAW cd = (LPNMLVCUSTOMDRAW)lParam;
                switch (cd->nmcd.dwDrawStage) {
                    case CDDS_PREPAINT:
                        SetWindowLongPtr(hwnd, DWLP_MSGRESULT, CDRF_NOTIFYITEMDRAW);
                        return TRUE;
                    case CDDS_ITEMPREPAINT: {
                        int idx = (int)cd->nmcd.dwItemSpec;
                        if (idx >= 0 && idx < g_serverCount) {
                            ServerRecord* r = &g_servers[idx];
                            if (r->origin == ORIGIN_EXPECTED && r->online == ONLINE_NO) {
                                cd->clrText = RGB(200, 0, 0);
                            } else if (r->online == ONLINE_YES) {
                                cd->clrText = RGB(0, 120, 0);
                            }
                        }
                        SetWindowLongPtr(hwnd, DWLP_MSGRESULT, CDRF_DODEFAULT);
                        return TRUE;
                    }
                }
            }
            return 0;
        }

        case WM_SCAN_PROGRESS: {
            char* ip = (char*)lParam;
            if (ip) {
                SetStatus("Scanning %s  (#%d)...", ip, (int)wParam + 1);
                LocalFree(ip);
            }
            return 0;
        }

        case WM_SCAN_DONE: {
            g_scanRunning = 0;
            EnableWindow(g_hBtnGet, TRUE);
            EnableWindow(g_hBtnVerifyHosts, TRUE);
            RefreshListView();
            SetStatus("Scan finished. %d server(s) found/updated.", (int)wParam);
            return 0;
        }

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDC_BTN_BUILDPLANT: OnBtnBuildPlant(); break;
                case IDC_BTN_IMPORTHOST: OnBtnImportHost(); break;
                case (IDC_BTN_IMPORTHOST + 100): OnBtnImportCsv(); break;
                case IDC_BTN_VERIFYHOSTS: StartScan(TRUE); break;
                case IDC_BTN_GET:        StartScan(FALSE); break;
                case IDC_BTN_PAUSE:      InterlockedExchange(&g_scanPaused, 1); SetStatus("Paused."); break;
                case IDC_BTN_RESUME:     InterlockedExchange(&g_scanPaused, 0); SetStatus("Resumed."); break;
                case IDC_BTN_STOP:       InterlockedExchange(&g_scanStop, 1); InterlockedExchange(&g_scanPaused, 0); SetStatus("Stopping..."); break;
                case IDC_BTN_GENERATE:   OnBtnGenerate(); break;
                case IDC_BTN_ACTIVATE:   OnBtnActivate(); break;
                case IDC_BTN_BUILDLICENSE: OnBtnBuildLicense(); break;
                case IDM_FILE_SAVE:
                    MessageBox(hwnd, "ذخیره‌سازی پروژه (XML/CSV) در نسخه بعدی کامل می‌شود.", "Save", MB_ICONINFORMATION);
                    break;
                case IDM_FILE_EXIT: PostMessage(hwnd, WM_CLOSE, 0, 0); break;
                case IDM_HELP_TOPICS: OpenHelpFile(); break;
                case IDM_HELP_ABOUT:
                    MessageBox(hwnd, "T2000 License Localization\r\nDeveloped by AHF", "About", MB_ICONINFORMATION);
                    break;
            }
            return 0;

        case WM_DESTROY:
            InterlockedExchange(&g_scanStop, 1);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmdLine, int nShow) {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icc);

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    ServerDb_Clear();

    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "T2000MainWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION); /* جایگزین با آیکون سفارشی - توضیحات در README */
    RegisterClass(&wc);

    g_hWnd = CreateWindow("T2000MainWnd", "T2000 License Localization - Main Control Panel",
                           WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           900, 640, NULL, NULL, hInst, NULL);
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
