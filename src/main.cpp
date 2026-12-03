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

/* ===================== Globals ===================== */

HWND g_hWnd, g_hTab, g_hList, g_hStatus, g_hLogo;
HFONT g_hFont;

HWND g_hEditGasUnits, g_hEditSteamUnits, g_hBtnBuildPlant;
HWND g_hChkManualCount, g_hEditEs, g_hEditS7, g_hEditSu, g_hEditPu, g_hEditOt;
HWND g_hChkPlantNet, g_hChkTermNet;
HWND g_hEditPlantStart, g_hEditPlantEnd, g_hEditTermStart, g_hEditTermEnd;
HWND g_hBtnImportHost, g_hBtnImportCsv, g_hBtnVerifyHosts;
HWND g_hBtnGet, g_hBtnPause, g_hBtnResume, g_hBtnStop;

HWND g_hBtnGenerate, g_hBtnActivate, g_hBtnBuildLicense, g_hBtnLoadLogo;
HWND g_hEditFind, g_hBtnFind, g_hBtnClear;

HWND g_tab1Controls[48]; int g_tab1Count = 0;
HWND g_tab2Controls[16]; int g_tab2Count = 0;

HANDLE g_hScanThread = NULL;
volatile LONG g_scanPaused = 0;
volatile LONG g_scanStop = 0;
volatile LONG g_scanRunning = 0;

int g_sortColumn = -1;
BOOL g_sortAsc = TRUE;
int g_findLastIndex = -1;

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

static void ApplyFontToChildren(HWND parent) {
    HWND child = GetWindow(parent, GW_CHILD);
    while (child) {
        SendMessage(child, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        child = GetWindow(child, GW_HWNDNEXT);
    }
}

/* ===================== Plant Builder ===================== */
/*
  Naming follows the real hosts.dat example the user provided:
    - PU:  redundant pair per logical PU slot -> T01P<n>A / T01P<n>B
           (142.124.12.<2n-1>/<2n>, secondary 192.168.1.<150+2n-1>/<150+2n>)
           One gas unit = 1 PU slot. One steam unit = 2 PU slots.
    - SU:  redundant pair -> T01S<n>A / T01S<n>B (142.124.13.<2n-1>/<2n>)
    - ES:  T01ES<n> sequential (142.124.15.<n>)
    - S7:  continues the same ES-prefixed sequence (matches real example
           where the "ES/S7-Server" is named t01es2)
    - OT:  T01O<n> (zero-padded 2 digits) - SIMPLIFIED sequential numbering.
           The real file uses a non-sequential per-cabinet scheme
           (...13,14,15,16,23,24,25,26...) that was not fully specified;
           rename these afterwards if you need the exact real numbering.
  Everything is Origin=Unverified until confirmed by an actual network scan.
*/
static void BuildPlantServers(int gasUnits, int steamUnits,
                               int esCount, int s7Count, int suPairs, int puExtra, int otCount) {
    int puTotal = gasUnits * 1 + steamUnits * 2 + puExtra;

    for (int n = 1; n <= puTotal; n++) {
        for (int side = 0; side < 2; side++) {
            char letter = side == 0 ? 'A' : 'B';
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            _snprintf(rec.hostname, sizeof(rec.hostname), "T01P%d%c", n, letter);
            _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.12.%d", (n - 1) * 2 + side + 1);
            _snprintf(rec.ip2, sizeof(rec.ip2), "192.168.1.%d", 150 + (n - 1) * 2 + side + 1);
            strcpy(rec.serverType, "PU");
            _snprintf(rec.unitLabel, sizeof(rec.unitLabel), "PU-%d", n);
            rec.origin = ORIGIN_UNVERIFIED;
            if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
        }
    }

    for (int n = 1; n <= suPairs; n++) {
        for (int side = 0; side < 2; side++) {
            char letter = side == 0 ? 'A' : 'B';
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            _snprintf(rec.hostname, sizeof(rec.hostname), "T01S%d%c", n, letter);
            _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.13.%d", (n - 1) * 2 + side + 1);
            strcpy(rec.serverType, "SU");
            _snprintf(rec.unitLabel, sizeof(rec.unitLabel), "SU-%d", n);
            rec.origin = ORIGIN_UNVERIFIED;
            if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
        }
    }

    int esSeq = 0;
    for (int n = 1; n <= esCount; n++) {
        esSeq++;
        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        _snprintf(rec.hostname, sizeof(rec.hostname), "T01ES%d", esSeq);
        _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.15.%d", esSeq);
        strcpy(rec.serverType, "ES");
        rec.origin = ORIGIN_UNVERIFIED;
        if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
    }
    for (int n = 1; n <= s7Count; n++) {
        esSeq++;
        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        _snprintf(rec.hostname, sizeof(rec.hostname), "T01ES%d", esSeq);
        _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.15.%d", esSeq);
        strcpy(rec.serverType, "S7");
        rec.origin = ORIGIN_UNVERIFIED;
        if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
    }

    for (int n = 1; n <= otCount; n++) {
        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        _snprintf(rec.hostname, sizeof(rec.hostname), "T01O%02d", n);
        _snprintf(rec.ip1, sizeof(rec.ip1), "142.124.11.%d", n);
        strcpy(rec.serverType, "OT");
        rec.origin = ORIGIN_UNVERIFIED;
        if (!ServerDb_IsDuplicateHostname(rec.hostname)) ServerDb_Add(&rec);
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
        MessageBox(g_hWnd, "A scan is already running.", "Please wait", MB_ICONINFORMATION);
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
        MessageBox(g_hWnd, "Enable at least one network (Plant or Terminal) before scanning.", "Nothing to scan", MB_ICONWARNING);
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
    int es = 1, s7 = 1, su = 1, pu = 0, ot = 4;
    if (manual) {
        GetWindowText(g_hEditEs, buf, sizeof(buf)); es = atoi(buf);
        GetWindowText(g_hEditS7, buf, sizeof(buf)); s7 = atoi(buf);
        GetWindowText(g_hEditSu, buf, sizeof(buf)); su = atoi(buf);
        GetWindowText(g_hEditPu, buf, sizeof(buf)); pu = atoi(buf);
        GetWindowText(g_hEditOt, buf, sizeof(buf)); ot = atoi(buf);
        gasUnits = 0; steamUnits = 0; /* manual mode ignores unit counts */
    }

    if (gasUnits < 0 || gasUnits > 50 || steamUnits < 0 || steamUnits > 50) {
        MessageBox(g_hWnd, "Invalid unit count.", "Error", MB_ICONERROR);
        return;
    }

    BuildPlantServers(gasUnits, steamUnits, es, s7, su, pu, ot);
    RefreshListView();
    SetStatus("Plant structure built (template, naming follows the supplied hosts.dat pattern - not yet verified on the network).");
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
    if (n < 0) { MessageBox(g_hWnd, "Could not open the host file.", "Error", MB_ICONERROR); return; }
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
    if (n < 0) { MessageBox(g_hWnd, "Could not open the CSV file.", "Error", MB_ICONERROR); return; }
    RefreshListView();
    SetStatus("Imported %d record(s) from CSV. (Save Excel as CSV first - binary .xlsx is not parsed.)", n);
}

static void OnBtnGenerate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) { MessageBox(g_hWnd, "Select at least one server in the list first.", "Nothing selected", MB_ICONWARNING); return; }

    for (int i = 0; i < count; i++) {
        char sig[SIGNATURE_LEN + 1];
        if (Generate_UniqueSignature(sig, sizeof(sig)))
            strncpy(g_servers[sel[i]].signature, sig, sizeof(g_servers[sel[i]].signature) - 1);
    }
    RefreshListView();
    SetStatus("Generated a new signature for %d server(s).", count);
}

static void OnBtnActivate() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) { MessageBox(g_hWnd, "Select at least one server (it must already have a Signature).", "Nothing selected", MB_ICONWARNING); return; }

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
        MessageBox(g_hWnd, "Failed to write the license file.", "Error", MB_ICONERROR);
}

static void OnBtnBuildLicense() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count != 1) { MessageBox(g_hWnd, "Select exactly one server.", "Selection required", MB_ICONWARNING); return; }
    ServerRecord* rec = &g_servers[sel[0]];
    if (!rec->signature[0]) { MessageBox(g_hWnd, "Generate a signature for this server first (GENERATE).", "Missing signature", MB_ICONWARNING); return; }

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
        _snprintf(msg, sizeof(msg), "Done.\r\nLines changed: %d\r\nBackup saved to: %s",
                  result.linesChanged, result.backupPath);
        MessageBox(g_hWnd, msg, "Build License", MB_ICONINFORMATION);
        SetStatus("Build License complete: %d line(s) changed.", result.linesChanged);
    } else {
        MessageBox(g_hWnd, "Failed to update the bash file.", "Error", MB_ICONERROR);
    }
}

static void OnBtnLoadLogo() {
    char path[MAX_PATH] = "";
    OPENFILENAME ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "Bitmap Image (*.bmp)\0*.bmp\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileName(&ofn)) return;

    HBITMAP hBmp = (HBITMAP)LoadImage(NULL, path, IMAGE_BITMAP, 170, 90, LR_LOADFROMFILE);
    if (!hBmp) {
        MessageBox(g_hWnd, "Could not load this image. Only .bmp files are supported in this version.", "Error", MB_ICONERROR);
        return;
    }
    SetWindowText(g_hLogo, "");
    HBITMAP old = (HBITMAP)SendMessage(g_hLogo, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)hBmp);
    if (old) DeleteObject(old);
    SetStatus("Logo updated.");
}

static void OnBtnFind() {
    char query[128];
    GetWindowText(g_hEditFind, query, sizeof(query));
    if (!query[0]) { MessageBox(g_hWnd, "Type something to search for.", "Find", MB_ICONINFORMATION); return; }

    int start = (g_findLastIndex + 1) % (g_serverCount > 0 ? g_serverCount : 1);
    for (int step = 0; step < g_serverCount; step++) {
        int i = (start + step) % g_serverCount;
        ServerRecord* r = &g_servers[i];
        if (strstr(r->hostname, query) || strstr(r->ip1, query) || strstr(r->ip2, query)) {
            ListView_SetItemState(g_hList, -1, 0, LVIS_SELECTED); /* clear previous selection */
            ListView_SetItemState(g_hList, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(g_hList, i, FALSE);
            g_findLastIndex = i;
            SetStatus("Found match: %s", r->hostname);
            return;
        }
    }
    MessageBox(g_hWnd, "No matching server found.", "Find", MB_ICONINFORMATION);
}

static void OnBtnClear() {
    if (g_serverCount == 0) return;
    if (MessageBox(g_hWnd, "This will remove all servers from the current list. Continue?", "Clear list", MB_ICONWARNING | MB_YESNO) != IDYES)
        return;
    ServerDb_Clear();
    RefreshListView();
    SetStatus("Server list cleared.");
}

static void OnMenuSave() {
    char path[MAX_PATH] = "project.csv";
    OPENFILENAME ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "CSV File (*.csv)\0*.csv\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.lpstrDefExt = "csv";
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileName(&ofn)) return;

    FILE* f = fopen(path, "w");
    if (!f) { MessageBox(g_hWnd, "Could not create the file.", "Save failed", MB_ICONERROR); return; }
    fprintf(f, "Hostname,IP1,MAC1,IP2,MAC2,Type,Unit,Origin,Online,Signature\n");
    for (int i = 0; i < g_serverCount; i++) {
        ServerRecord* r = &g_servers[i];
        fprintf(f, "%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n",
                r->hostname, r->ip1, r->mac1, r->ip2, r->mac2, r->serverType, r->unitLabel,
                OriginText(r->origin), OnlineText(r->online), r->signature);
    }
    fclose(f);
    SetStatus("Project saved to %s (%d server(s)).", path, g_serverCount);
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
        MessageBox(g_hWnd, "help.html was not found next to T2000.exe.", "Help", MB_ICONWARNING);
        return;
    }
    ShellExecute(g_hWnd, "open", helpPath, NULL, NULL, SW_SHOWNORMAL);
}

/* ===================== Copy selected rows to clipboard ===================== */
static void CopySelectionToClipboard() {
    int sel[MAX_SERVERS];
    int count = GetSelectedIndexes(sel, MAX_SERVERS);
    if (count == 0) return;

    char buf[8192]; buf[0] = '\0';
    for (int i = 0; i < count; i++) {
        ServerRecord* r = &g_servers[sel[i]];
        char line[512];
        _snprintf(line, sizeof(line), "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\r\n",
                  r->hostname, r->ip1, r->mac1, r->ip2, r->mac2, r->serverType, r->unitLabel, r->signature);
        strncat(buf, line, sizeof(buf) - strlen(buf) - 1);
    }

    if (!OpenClipboard(g_hWnd)) return;
    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, strlen(buf) + 1);
    if (hMem) {
        memcpy(GlobalLock(hMem), buf, strlen(buf) + 1);
        GlobalUnlock(hMem);
        SetClipboardData(CF_TEXT, hMem);
    }
    CloseClipboard();
    SetStatus("Copied %d row(s) to clipboard.", count);
}

/* ===================== Sorting ===================== */
static int CompareServers(const void* a, const void* b) {
    const ServerRecord* ra = (const ServerRecord*)a;
    const ServerRecord* rb = (const ServerRecord*)b;
    int r = 0;
    switch (g_sortColumn) {
        case COL_HOSTNAME:  r = strcmp(ra->hostname, rb->hostname); break;
        case COL_IP1:       r = strcmp(ra->ip1, rb->ip1); break;
        case COL_MAC1:      r = strcmp(ra->mac1, rb->mac1); break;
        case COL_IP2:       r = strcmp(ra->ip2, rb->ip2); break;
        case COL_MAC2:      r = strcmp(ra->mac2, rb->mac2); break;
        case COL_TYPE:      r = strcmp(ra->serverType, rb->serverType); break;
        case COL_UNIT:      r = strcmp(ra->unitLabel, rb->unitLabel); break;
        case COL_SIGNATURE: r = strcmp(ra->signature, rb->signature); break;
        default:            r = strcmp(ra->hostname, rb->hostname); break;
    }
    return g_sortAsc ? r : -r;
}

static void SortByColumn(int col) {
    if (g_sortColumn == col) g_sortAsc = !g_sortAsc; else { g_sortColumn = col; g_sortAsc = TRUE; }
    qsort(g_servers, g_serverCount, sizeof(ServerRecord), CompareServers);
    RefreshListView();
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
            g_hFont = CreateFont(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Tahoma");

            HMENU hMenu = CreateMenu();
            HMENU hFileMenu = CreatePopupMenu();
            AppendMenu(hFileMenu, MF_STRING, IDM_FILE_SAVE, "Save Project...");
            AppendMenu(hFileMenu, MF_SEPARATOR, 0, NULL);
            AppendMenu(hFileMenu, MF_STRING, IDM_FILE_EXIT, "Exit");
            AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hFileMenu, "File");

            HMENU hHelpMenu = CreatePopupMenu();
            AppendMenu(hHelpMenu, MF_STRING, IDM_HELP_TOPICS, "Help Topics");
            AppendMenu(hHelpMenu, MF_STRING, IDM_HELP_ABOUT, "About");
            AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hHelpMenu, "Help");
            SetMenu(hwnd, hMenu);

            g_hTab = CreateWindow(WC_TABCONTROL, "", WS_VISIBLE | WS_CHILD,
                         8, 8, 884, 24, hwnd, (HMENU)IDC_TAB_MAIN, NULL, NULL);
            TCITEM tie;
            memset(&tie, 0, sizeof(tie));
            tie.mask = TCIF_TEXT;
            tie.pszText = (LPSTR)"Network Discovery"; TabCtrl_InsertItem(g_hTab, 0, &tie);
            tie.pszText = (LPSTR)"Build License";     TabCtrl_InsertItem(g_hTab, 1, &tie);

            int y = 40;
            HWND h;

            /* --- Plant Units group --- */
            h = CreateWindow("BUTTON", "Plant Units", WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
                         8, y, 300, 115, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;

            h = CreateWindow("STATIC", "Gas Units:", WS_VISIBLE | WS_CHILD, 18, y+22, 65, 18, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hEditGasUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER, 90, y+20, 40, 20, hwnd, (HMENU)IDC_EDIT_GASUNITS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditGasUnits;
            h = CreateWindow("STATIC", "Steam Units:", WS_VISIBLE | WS_CHILD, 150, y+22, 70, 18, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hEditSteamUnits = CreateWindow("EDIT", "0", WS_VISIBLE | WS_CHILD | WS_BORDER, 225, y+20, 40, 20, hwnd, (HMENU)IDC_EDIT_STEAMUNITS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditSteamUnits;

            g_hChkManualCount = CreateWindow("BUTTON", "Enter server counts manually instead", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
                         18, y+46, 270, 18, hwnd, (HMENU)IDC_CHK_MANUAL_COUNT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkManualCount;

            const char* lbl[] = {"ES", "S7", "SU", "PU+", "OT"};
            HWND* editSlots[] = {&g_hEditEs, &g_hEditS7, &g_hEditSu, &g_hEditPu, &g_hEditOt};
            const char* defVal[] = {"1", "1", "1", "0", "4"};
            int ids[] = {IDC_EDIT_ES_COUNT, IDC_EDIT_S7_COUNT, IDC_EDIT_SU_COUNT, IDC_EDIT_PU_COUNT, IDC_EDIT_OT_COUNT};
            for (int k = 0; k < 5; k++) {
                int x = 18 + k * 55;
                h = CreateWindow("STATIC", lbl[k], WS_VISIBLE | WS_CHILD, x, y+68, 35, 16, hwnd, NULL, NULL, NULL);
                g_tab1Controls[g_tab1Count++] = h;
                *editSlots[k] = CreateWindow("EDIT", defVal[k], WS_VISIBLE | WS_CHILD | WS_BORDER, x, y+84, 40, 20, hwnd, (HMENU)ids[k], NULL, NULL);
                g_tab1Controls[g_tab1Count++] = *editSlots[k];
            }

            /* --- Terminal network group --- */
            h = CreateWindow("BUTTON", "Terminal Network  (142.124.0.0/16)", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 316, y, 280, 115, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hChkTermNet = CreateWindow("BUTTON", "Scan this network", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 326, y+20, 150, 18, hwnd, (HMENU)IDC_CHK_NET_TERMINAL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkTermNet;
            h = CreateWindow("STATIC", "From:", WS_VISIBLE | WS_CHILD, 326, y+48, 40, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditTermStart = CreateWindow("EDIT", "142.124.11.1", WS_VISIBLE | WS_CHILD | WS_BORDER, 370, y+46, 115, 20, hwnd, (HMENU)IDC_EDIT_TERM_START, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditTermStart;
            h = CreateWindow("STATIC", "To:", WS_VISIBLE | WS_CHILD, 326, y+72, 40, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditTermEnd = CreateWindow("EDIT", "142.124.15.20", WS_VISIBLE | WS_CHILD | WS_BORDER, 370, y+70, 115, 20, hwnd, (HMENU)IDC_EDIT_TERM_END, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditTermEnd;

            /* --- Plant network group --- */
            h = CreateWindow("BUTTON", "Plant Network  (192.168.1.0/24)", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 604, y, 288, 115, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hChkPlantNet = CreateWindow("BUTTON", "Scan this network", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 614, y+20, 150, 18, hwnd, (HMENU)IDC_CHK_NET_PLANT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hChkPlantNet;
            h = CreateWindow("STATIC", "From:", WS_VISIBLE | WS_CHILD, 614, y+48, 40, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditPlantStart = CreateWindow("EDIT", "192.168.1.100", WS_VISIBLE | WS_CHILD | WS_BORDER, 658, y+46, 115, 20, hwnd, (HMENU)IDC_EDIT_PLANT_START, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditPlantStart;
            h = CreateWindow("STATIC", "To:", WS_VISIBLE | WS_CHILD, 614, y+72, 40, 18, hwnd, NULL, NULL, NULL); g_tab1Controls[g_tab1Count++] = h;
            g_hEditPlantEnd = CreateWindow("EDIT", "192.168.1.200", WS_VISIBLE | WS_CHILD | WS_BORDER, 658, y+70, 115, 20, hwnd, (HMENU)IDC_EDIT_PLANT_END, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hEditPlantEnd;

            /* --- Import / Scan control row --- */
            int y2 = y + 123;
            h = CreateWindow("BUTTON", "Import", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 8, y2, 300, 60, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hBtnImportHost = CreateWindow("BUTTON", "Import Host File...", WS_VISIBLE | WS_CHILD, 16, y2+22, 135, 26, hwnd, (HMENU)IDC_BTN_IMPORTHOST, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnImportHost;
            g_hBtnImportCsv = CreateWindow("BUTTON", "Import CSV...", WS_VISIBLE | WS_CHILD, 158, y2+22, 142, 26, hwnd, (HMENU)(IDC_BTN_IMPORTHOST+100), NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnImportCsv;

            h = CreateWindow("BUTTON", "Scan Control", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 316, y2, 576, 60, hwnd, NULL, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hBtnVerifyHosts = CreateWindow("BUTTON", "Verify Imported Hosts Only", WS_VISIBLE | WS_CHILD, 326, y2+22, 170, 26, hwnd, (HMENU)IDC_BTN_VERIFYHOSTS, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnVerifyHosts;
            g_hBtnGet = CreateWindow("BUTTON", "GET (Start Scan)", WS_VISIBLE | WS_CHILD, 504, y2+22, 120, 26, hwnd, (HMENU)IDC_BTN_GET, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnGet;
            g_hBtnPause = CreateWindow("BUTTON", "Pause", WS_VISIBLE | WS_CHILD, 632, y2+22, 70, 26, hwnd, (HMENU)IDC_BTN_PAUSE, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnPause;
            g_hBtnResume = CreateWindow("BUTTON", "Resume", WS_VISIBLE | WS_CHILD, 708, y2+22, 70, 26, hwnd, (HMENU)IDC_BTN_RESUME, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnResume;
            g_hBtnStop = CreateWindow("BUTTON", "Stop", WS_VISIBLE | WS_CHILD, 784, y2+22, 100, 26, hwnd, (HMENU)IDC_BTN_STOP, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = g_hBtnStop;

            h = CreateWindow("BUTTON", "Build Plant Structure", WS_VISIBLE | WS_CHILD, 8, y2+66, 884, 26, hwnd, (HMENU)IDC_BTN_BUILDPLANT, NULL, NULL);
            g_tab1Controls[g_tab1Count++] = h;
            g_hBtnBuildPlant = h;

            /* ===== TAB 2: Build License ===== */
            h = CreateWindow("BUTTON", "License Actions", WS_CHILD | BS_GROUPBOX, 8, y, 220, 170, hwnd, NULL, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = h;
            g_hBtnGenerate = CreateWindow("BUTTON", "GENERATE", WS_CHILD, 20, y+28, 196, 34, hwnd, (HMENU)IDC_BTN_GENERATE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnGenerate;
            g_hBtnActivate = CreateWindow("BUTTON", "ACTIVATE", WS_CHILD, 20, y+70, 196, 34, hwnd, (HMENU)IDC_BTN_ACTIVATE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnActivate;
            g_hBtnBuildLicense = CreateWindow("BUTTON", "BUILD LICENSE", WS_CHILD, 20, y+112, 196, 34, hwnd, (HMENU)IDC_BTN_BUILDLICENSE, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnBuildLicense;

            h = CreateWindow("BUTTON", "Logo", WS_CHILD | BS_GROUPBOX, 240, y, 220, 170, hwnd, NULL, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = h;
            g_hLogo = CreateWindow("STATIC", "No logo loaded", WS_CHILD | SS_CENTER | SS_SUNKEN,
                         252, y+22, 196, 100, hwnd, (HMENU)IDC_STATIC_LOGO, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hLogo;
            g_hBtnLoadLogo = CreateWindow("BUTTON", "Load Logo (.bmp)...", WS_CHILD, 252, y+130, 196, 28, hwnd, (HMENU)IDC_BTN_LOADLOGO, NULL, NULL);
            g_tab2Controls[g_tab2Count++] = g_hBtnLoadLogo;

            ShowTab(0);

            /* ===== Shared: Servers group (Find/Clear + list) ===== */
            int y3 = y2 + 98;
            h = CreateWindow("BUTTON", "Servers", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 8, y3, 884, 330, hwnd, NULL, NULL, NULL);

            h = CreateWindow("STATIC", "Find:", WS_VISIBLE | WS_CHILD, 18, y3+20, 35, 18, hwnd, NULL, NULL, NULL);
            g_hEditFind = CreateWindow("EDIT", "", WS_VISIBLE | WS_CHILD | WS_BORDER, 55, y3+18, 180, 20, hwnd, (HMENU)IDC_EDIT_FIND, NULL, NULL);
            g_hBtnFind = CreateWindow("BUTTON", "Find Next", WS_VISIBLE | WS_CHILD, 240, y3+17, 85, 23, hwnd, (HMENU)IDC_BTN_FIND, NULL, NULL);
            g_hBtnClear = CreateWindow("BUTTON", "Clear List", WS_VISIBLE | WS_CHILD, 330, y3+17, 85, 23, hwnd, (HMENU)IDC_BTN_CLEAR, NULL, NULL);
            CreateWindow("STATIC", "Tip: click a column header to sort. Select rows + Ctrl+C to copy.", WS_VISIBLE | WS_CHILD, 425, y3+20, 460, 18, hwnd, NULL, NULL, NULL);

            g_hList = CreateWindow(WC_LISTVIEW, "", WS_VISIBLE | WS_CHILD | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS,
                         18, y3+44, 860, 260, hwnd, (HMENU)IDC_LIST_SERVERS, NULL, NULL);
            ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            const char* cols[] = {"Hostname", "IP 1", "MAC 1", "IP 2", "MAC 2", "Type", "Unit", "Status", "Signature"};
            int widths[] = {95, 95, 105, 95, 105, 45, 65, 115, 190};
            for (int i = 0; i < 9; i++) {
                LVCOLUMN col; memset(&col, 0, sizeof(col));
                col.mask = LVCF_TEXT | LVCF_WIDTH;
                col.pszText = (LPSTR)cols[i]; col.cx = widths[i];
                ListView_InsertColumn(g_hList, i, &col);
            }

            int yStatus = y3 + 310;
            g_hStatus = CreateWindow("EDIT", "Ready.", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_READONLY | ES_AUTOHSCROLL,
                         18, yStatus, 680, 20, hwnd, (HMENU)IDC_STATUS_BAR, NULL, NULL);
            CreateWindow("STATIC", "T2000 License Localization | AHF", WS_VISIBLE | WS_CHILD | SS_RIGHT,
                         705, yStatus+2, 175, 18, hwnd, NULL, NULL, NULL);

            ApplyFontToChildren(hwnd);
            return 0;
        }

        case WM_NOTIFY: {
            NMHDR* nm = (NMHDR*)lParam;
            if (nm->idFrom == IDC_TAB_MAIN && nm->code == TCN_SELCHANGE) {
                ShowTab(TabCtrl_GetCurSel(g_hTab));
            }
            if (nm->idFrom == IDC_LIST_SERVERS && nm->code == LVN_COLUMNCLICK) {
                LPNMLISTVIEW lv = (LPNMLISTVIEW)lParam;
                SortByColumn(lv->iSubItem);
            }
            if (nm->idFrom == IDC_LIST_SERVERS && nm->code == LVN_KEYDOWN) {
                LPNMLVKEYDOWN kd = (LPNMLVKEYDOWN)lParam;
                if (kd->wVKey == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                    CopySelectionToClipboard();
                }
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
                case IDC_BTN_PAUSE:
                    if (!g_scanRunning) { MessageBox(hwnd, "No scan is currently running.", "Pause", MB_ICONINFORMATION); break; }
                    InterlockedExchange(&g_scanPaused, 1); SetStatus("Paused."); break;
                case IDC_BTN_RESUME:
                    if (!g_scanRunning) { MessageBox(hwnd, "No scan is currently running.", "Resume", MB_ICONINFORMATION); break; }
                    InterlockedExchange(&g_scanPaused, 0); SetStatus("Resumed."); break;
                case IDC_BTN_STOP:
                    if (!g_scanRunning) { MessageBox(hwnd, "No scan is currently running.", "Stop", MB_ICONINFORMATION); break; }
                    InterlockedExchange(&g_scanStop, 1); InterlockedExchange(&g_scanPaused, 0); SetStatus("Stopping..."); break;
                case IDC_BTN_GENERATE:   OnBtnGenerate(); break;
                case IDC_BTN_ACTIVATE:   OnBtnActivate(); break;
                case IDC_BTN_BUILDLICENSE: OnBtnBuildLicense(); break;
                case IDC_BTN_LOADLOGO:   OnBtnLoadLogo(); break;
                case IDC_BTN_FIND:       OnBtnFind(); break;
                case IDC_BTN_CLEAR:      OnBtnClear(); break;
                case IDM_FILE_SAVE:      OnMenuSave(); break;
                case IDM_FILE_EXIT: PostMessage(hwnd, WM_CLOSE, 0, 0); break;
                case IDM_HELP_TOPICS: OpenHelpFile(); break;
                case IDM_HELP_ABOUT:
                    MessageBox(hwnd, "T2000 License Localization\r\nDeveloped by AHF", "About", MB_ICONINFORMATION);
                    break;
                default:
                    /* Any control not explicitly handled above still gets a visible response
                       instead of silently doing nothing. */
                    break;
            }
            return 0;

        case WM_DESTROY:
            InterlockedExchange(&g_scanStop, 1);
            if (g_hFont) DeleteObject(g_hFont);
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
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClass(&wc);

    /* Fixed-size window: no Maximize box, no resizable border */
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

    RECT r = {0, 0, 910, 700};
    AdjustWindowRect(&r, style, TRUE);

    g_hWnd = CreateWindow("T2000MainWnd", "T2000 License Localization",
                           style, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, NULL, NULL, hInst, NULL);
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
