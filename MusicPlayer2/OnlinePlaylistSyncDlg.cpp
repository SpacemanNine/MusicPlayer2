#include "stdafx.h"
#include "OnlinePlaylistSyncDlg.h"
#include "MusicPlayer2.h"
#include "Player.h"
#include "MusicPlayerCmdHelper.h"
#include <thread>

namespace
{
    std::vector<BYTE> BuildSyncDialogTemplate(DWORD style, short cx_dlu, short cy_dlu)
    {
        std::vector<BYTE> buf(sizeof(DLGTEMPLATE) + sizeof(WORD) * 3, 0);
        DLGTEMPLATE* p = reinterpret_cast<DLGTEMPLATE*>(buf.data());
        p->style = style;
        p->dwExtendedStyle = 0;
        p->cdit = 0;
        p->x = 0;
        p->y = 0;
        p->cx = cx_dlu;
        p->cy = cy_dlu;
        return buf;
    }

    void InitDialogUiFont(CFont& font)
    {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
            font.CreateFontIndirectW(&ncm.lfMessageFont);
        else
            font.CreateStockObject(DEFAULT_GUI_FONT);
    }
}

COnlinePlaylistSyncDlg::COnlinePlaylistSyncDlg(CWnd* pParent)
{
    m_dlg_template = BuildSyncDialogTemplate(
        WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        340, 230);
    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_dlg_template.data()), pParent);
}

COnlinePlaylistSyncDlg::~COnlinePlaylistSyncDlg()
{
}

BEGIN_MESSAGE_MAP(COnlinePlaylistSyncDlg, CDialog)
    ON_BN_CLICKED(IDC_BTN_FETCH, &COnlinePlaylistSyncDlg::OnBtnFetch)
    ON_BN_CLICKED(IDC_BTN_IMPORT_JSON, &COnlinePlaylistSyncDlg::OnBtnImportJson)
    ON_BN_CLICKED(IDC_BTN_SYNC_SELECTED, &COnlinePlaylistSyncDlg::OnBtnSyncSelected)
    ON_MESSAGE(WM_SYNC_PROGRESS, &COnlinePlaylistSyncDlg::OnSyncProgress)
    ON_MESSAGE(WM_FETCH_DONE, &COnlinePlaylistSyncDlg::OnFetchDone)
    ON_MESSAGE(WM_SYNC_DONE, &COnlinePlaylistSyncDlg::OnSyncDone)
END_MESSAGE_MAP()

BOOL COnlinePlaylistSyncDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    InitDialogUiFont(m_font);
    SetFont(&m_font);

    SetWindowTextW(theApp.m_str_table.LoadText(L"TITLE_ONLINE_SYNC_MANAGE").c_str());

    const int margin = theApp.DPI(14);
    const int gap = theApp.DPI(8);
    const int dlg_w = theApp.DPI(660);
    const int dlg_h = theApp.DPI(460);
    const int top_h = theApp.DPI(26);
    const int btn_h = theApp.DPI(28);

    CRect rc(0, 0, dlg_w, dlg_h);
    AdjustWindowRectEx(&rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOMOVE);
    CenterWindow(GetParent());

    // 顶部栏：ncm-cli 路径 + 拉取歌单 + 导入 JSON
    int x = margin;
    const int label_w = theApp.DPI(68);
    const int fetch_w = theApp.DPI(120);
    const int import_w = theApp.DPI(118);
    const int edit_w = dlg_w - margin * 2 - label_w - fetch_w - import_w - gap * 3;

    m_label_cli.Create(L"ncm-cli:", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
        CRect(x, margin, x + label_w, margin + top_h), this, IDC_STATIC_CLI_LABEL);
    m_label_cli.SetFont(&m_font);
    x += label_w + gap;

    m_edit_cli.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
        CRect(x, margin, x + edit_w, margin + top_h), this, IDC_EDIT_CLI_PATH);
    m_edit_cli.SetFont(&m_font);
    m_edit_cli.SetWindowTextW(COnlinePlaylistSyncMgr::GetInstance().GetNcmCliPath().c_str());
    x += edit_w + gap;

    m_btn_fetch.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_FETCH_PLAYLISTS").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(x, margin, x + fetch_w, margin + top_h), this, IDC_BTN_FETCH);
    m_btn_fetch.SetFont(&m_font);
    x += fetch_w + gap;

    m_btn_import_json.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_IMPORT_JSON").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(x, margin, dlg_w - margin, margin + top_h), this, IDC_BTN_IMPORT_JSON);
    m_btn_import_json.SetFont(&m_font);

    // 中间歌单列表
    const int list_top = margin + top_h + theApp.DPI(10);
    const int bottom_y = dlg_h - margin - btn_h;
    const int list_bottom = bottom_y - theApp.DPI(10);

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
        CRect(margin, list_top, dlg_w - margin, list_bottom), this, IDC_LIST_PLAYLISTS);
    m_list.SetFont(&m_font);
    m_list.SetExtendedStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    m_list.InsertColumn(0, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_PLAYLIST").c_str(), LVCFMT_LEFT, theApp.DPI(300));
    m_list.InsertColumn(1, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_TYPE").c_str(), LVCFMT_LEFT, theApp.DPI(100));
    m_list.InsertColumn(2, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_COUNT").c_str(), LVCFMT_RIGHT, theApp.DPI(80));
    m_list.InsertColumn(3, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_SYNC_STATE").c_str(), LVCFMT_LEFT, theApp.DPI(130));

    // 底部状态与操作按钮
    const int sync_w = theApp.DPI(120);
    const int close_w = theApp.DPI(86);
    const int status_w = dlg_w - margin * 2 - sync_w - close_w - gap * 2;

    m_status.Create(theApp.m_str_table.LoadText(L"MSG_ONLINE_SYNC_HINT").c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX,
        CRect(margin, bottom_y, margin + status_w, bottom_y + btn_h), this, IDC_STATIC_STATUS);
    m_status.SetFont(&m_font);

    m_btn_sync.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_SYNC_SELECTED").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        CRect(dlg_w - margin - close_w - gap - sync_w, bottom_y, dlg_w - margin - close_w - gap, bottom_y + btn_h),
        this, IDC_BTN_SYNC_SELECTED);
    m_btn_sync.SetFont(&m_font);
    m_btn_sync.EnableWindow(FALSE);

    m_btn_close.Create(theApp.m_str_table.LoadText(L"TXT_CLOSE").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(dlg_w - margin - close_w, bottom_y, dlg_w - margin, bottom_y + btn_h),
        this, IDCANCEL);
    m_btn_close.SetFont(&m_font);

    // 预先展示已同步过的歌单记录
    auto existing = COnlinePlaylistSyncMgr::GetInstance().GetSyncedPlaylists();
    for (const auto& cfg : existing)
    {
        if (cfg.provider == L"ncm-cli" && !cfg.encrypted_id.empty())
        {
            OnlinePlaylistInfo info;
            info.platform = cfg.platform;
            info.provider = cfg.provider;
            info.encrypted_id = cfg.encrypted_id;
            info.original_id = cfg.original_id;
            info.name = cfg.name;
            info.special_type = cfg.special_type;
            m_remote_playlists.push_back(std::move(info));
        }
    }
    if (!m_remote_playlists.empty())
    {
        PopulatePlaylistList();
        m_btn_sync.EnableWindow(TRUE);
    }

    return TRUE;
}

void COnlinePlaylistSyncDlg::OnCancel()
{
    if (m_busy)
    {
        MessageBoxW(theApp.m_str_table.LoadText(L"MSG_ONLINE_SYNC_BUSY").c_str(), nullptr, MB_ICONINFORMATION | MB_OK);
        return;
    }
    CDialog::OnCancel();
}

void COnlinePlaylistSyncDlg::SetBusyState(bool busy)
{
    m_busy = busy;
    m_edit_cli.EnableWindow(!busy);
    m_btn_fetch.EnableWindow(!busy);
    m_btn_import_json.EnableWindow(!busy);
    m_list.EnableWindow(!busy);
    m_btn_sync.EnableWindow(!busy && !m_remote_playlists.empty());
    m_btn_close.EnableWindow(!busy);
}

void COnlinePlaylistSyncDlg::PopulatePlaylistList()
{
    m_list.DeleteAllItems();
    for (size_t i = 0; i < m_remote_playlists.size(); ++i)
    {
        const auto& pl = m_remote_playlists[i];
        int row = m_list.InsertItem(static_cast<int>(i), pl.name.c_str());

        std::wstring type_str;
        if (pl.special_type == 5)
            type_str = theApp.m_str_table.LoadText(L"TXT_ONLINE_TYPE_FAVOURITE");
        else if (pl.subscribed)
            type_str = theApp.m_str_table.LoadText(L"TXT_ONLINE_TYPE_COLLECTED");
        else
            type_str = theApp.m_str_table.LoadText(L"TXT_ONLINE_TYPE_CREATED");

        m_list.SetItemText(row, 1, type_str.c_str());
        m_list.SetItemText(row, 2, pl.track_count > 0 ? std::to_wstring(pl.track_count).c_str() : L"-");

        SyncedPlaylistConfig cfg;
        bool already_synced = COnlinePlaylistSyncMgr::GetInstance().FindSyncedPlaylistByRemoteId(pl.platform, pl.original_id, cfg);
        std::wstring state_str = theApp.m_str_table.LoadText(already_synced ? L"TXT_ONLINE_STATE_SYNCED" : L"TXT_ONLINE_STATE_NOT_SYNCED");
        m_list.SetItemText(row, 3, state_str.c_str());
        m_list.SetCheck(row, already_synced ? TRUE : FALSE);
    }
}

void COnlinePlaylistSyncDlg::OnBtnFetch()
{
    if (m_busy)
        return;

    CString cli_text;
    m_edit_cli.GetWindowTextW(cli_text);
    COnlinePlaylistSyncMgr::GetInstance().SetNcmCliPath(cli_text.GetString());

    SetBusyState(true);
    m_status.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_FETCHING_PLAYLISTS").c_str());

    HWND hWnd = m_hWnd;
    std::thread([hWnd]() {
        auto* payload = new FetchResultPayload();
        payload->ok = COnlinePlaylistSyncMgr::GetInstance().FetchRemotePlaylists(
            payload->playlists,
            payload->err_msg,
            [hWnd](const std::wstring& msg) {
                if (::IsWindow(hWnd))
                {
                    auto* pStr = new std::wstring(msg);
                    ::PostMessageW(hWnd, WM_SYNC_PROGRESS, 0, reinterpret_cast<LPARAM>(pStr));
                }
            });
        if (::IsWindow(hWnd))
            ::PostMessageW(hWnd, WM_FETCH_DONE, 0, reinterpret_cast<LPARAM>(payload));
        else
            delete payload;
    }).detach();
}

void COnlinePlaylistSyncDlg::OnBtnImportJson()
{
    if (m_busy)
        return;

    CFileDialog dlg(TRUE, L"json", nullptr, OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST,
        L"JSON Files (*.json)|*.json|All Files (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK)
        return;

    std::wstring json_path = dlg.GetPathName().GetString();
    std::wstring local_playlist_path;
    OnlineSyncMergeStats stats;
    std::wstring err_msg;
    if (!COnlinePlaylistSyncMgr::GetInstance().ImportFromJsonFile(json_path, local_playlist_path, stats, err_msg))
    {
        MessageBoxW(err_msg.c_str(), nullptr, MB_ICONERROR | MB_OK);
        return;
    }

    m_synced_paths.push_back(local_playlist_path);
    CMusicPlayerCmdHelper::RefreshMediaTabData(CMusicPlayerCmdHelper::ML_PLAYLIST);
    if (CPlayer::GetInstance().IsPlaylistMode() && CPlayer::GetInstance().GetPlaylistPath() == local_playlist_path)
    {
        CPlayer::GetInstance().ReloadPlaylist(MR_MIN_REQUIRED, false);
    }

    int unbound_cnt = (std::max)(0, stats.total_remote_count - stats.already_bound_count);
    std::wstring summary = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_SYNC_SUMMARY",
        { 1, stats.added_count, stats.updated_count, stats.removed_placeholder_count, stats.preserved_local_count, unbound_cnt });
    m_status.SetWindowTextW(summary.c_str());

    if (unbound_cnt > 0)
    {
        std::wstring prompt = summary + L"\r\n\r\n" + theApp.m_str_table.LoadText(L"MSG_ONLINE_ASK_AUTO_MATCH");
        if (MessageBoxW(prompt.c_str(), nullptr, MB_ICONQUESTION | MB_YESNO) == IDYES)
        {
            m_request_auto_match = true;
            EndDialog(IDOK);
            return;
        }
    }
    else
    {
        MessageBoxW(summary.c_str(), nullptr, MB_ICONINFORMATION | MB_OK);
    }
}

void COnlinePlaylistSyncDlg::OnBtnSyncSelected()
{
    if (m_busy)
        return;

    CString cli_text;
    m_edit_cli.GetWindowTextW(cli_text);
    COnlinePlaylistSyncMgr::GetInstance().SetNcmCliPath(cli_text.GetString());

    std::vector<OnlinePlaylistInfo> selected;
    for (int i = 0; i < m_list.GetItemCount() && i < static_cast<int>(m_remote_playlists.size()); ++i)
    {
        if (m_list.GetCheck(i))
            selected.push_back(m_remote_playlists[i]);
    }

    if (selected.empty())
    {
        MessageBoxW(theApp.m_str_table.LoadText(L"MSG_ONLINE_SELECT_AT_LEAST_ONE").c_str(), nullptr, MB_ICONINFORMATION | MB_OK);
        return;
    }

    SetBusyState(true);
    HWND hWnd = m_hWnd;
    std::thread([hWnd, selected]() {
        auto* payload = new SyncResultPayload();
        payload->ok = true;
        for (const auto& pl : selected)
        {
            std::wstring local_path;
            OnlineSyncMergeStats stats;
            std::wstring err;
            bool ok = COnlinePlaylistSyncMgr::GetInstance().SyncPlaylist(
                pl,
                local_path,
                stats,
                err,
                [hWnd](const std::wstring& msg) {
                    if (::IsWindow(hWnd))
                    {
                        auto* pStr = new std::wstring(msg);
                        ::PostMessageW(hWnd, WM_SYNC_PROGRESS, 0, reinterpret_cast<LPARAM>(pStr));
                    }
                });
            if (!ok)
            {
                payload->ok = false;
                payload->err_msg = err;
                break;
            }
            payload->synced_playlist_count++;
            payload->total_added += stats.added_count;
            payload->total_updated += stats.updated_count;
            payload->total_removed += stats.removed_placeholder_count;
            payload->total_preserved_local += stats.preserved_local_count;
            payload->total_unbound += (std::max)(0, stats.total_remote_count - stats.already_bound_count);
            payload->synced_paths.push_back(local_path);
        }

        if (::IsWindow(hWnd))
            ::PostMessageW(hWnd, WM_SYNC_DONE, 0, reinterpret_cast<LPARAM>(payload));
        else
            delete payload;
    }).detach();
}

LRESULT COnlinePlaylistSyncDlg::OnSyncProgress(WPARAM wParam, LPARAM lParam)
{
    std::unique_ptr<std::wstring> msg(reinterpret_cast<std::wstring*>(lParam));
    if (msg)
        m_status.SetWindowTextW(msg->c_str());
    return 0;
}

LRESULT COnlinePlaylistSyncDlg::OnFetchDone(WPARAM wParam, LPARAM lParam)
{
    std::unique_ptr<FetchResultPayload> payload(reinterpret_cast<FetchResultPayload*>(lParam));
    SetBusyState(false);

    if (!payload || !payload->ok)
    {
        std::wstring err = payload ? payload->err_msg : L"Unknown error";
        m_status.SetWindowTextW(err.c_str());
        MessageBoxW(err.c_str(), nullptr, MB_ICONERROR | MB_OK);
        return 0;
    }

    m_remote_playlists = std::move(payload->playlists);
    PopulatePlaylistList();
    m_btn_sync.EnableWindow(!m_remote_playlists.empty());

    std::wstring status = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_FETCH_DONE", { m_remote_playlists.size() });
    m_status.SetWindowTextW(status.c_str());
    return 0;
}

LRESULT COnlinePlaylistSyncDlg::OnSyncDone(WPARAM wParam, LPARAM lParam)
{
    std::unique_ptr<SyncResultPayload> payload(reinterpret_cast<SyncResultPayload*>(lParam));
    SetBusyState(false);

    if (!payload || !payload->ok)
    {
        std::wstring err = payload ? payload->err_msg : L"Sync failed";
        m_status.SetWindowTextW(err.c_str());
        MessageBoxW(err.c_str(), nullptr, MB_ICONERROR | MB_OK);
        return 0;
    }

    for (const auto& p : payload->synced_paths)
        m_synced_paths.push_back(p);

    PopulatePlaylistList();
    CMusicPlayerCmdHelper::RefreshMediaTabData(CMusicPlayerCmdHelper::ML_PLAYLIST);
    if (CPlayer::GetInstance().IsPlaylistMode())
    {
        const std::wstring cur_pl = CPlayer::GetInstance().GetPlaylistPath();
        if (std::find(payload->synced_paths.begin(), payload->synced_paths.end(), cur_pl) != payload->synced_paths.end())
        {
            CPlayer::GetInstance().ReloadPlaylist(MR_MIN_REQUIRED, false);
        }
    }

    std::wstring summary = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_SYNC_SUMMARY",
        { payload->synced_playlist_count, payload->total_added, payload->total_updated,
          payload->total_removed, payload->total_preserved_local, payload->total_unbound });
    m_status.SetWindowTextW(summary.c_str());

    if (payload->total_unbound > 0)
    {
        std::wstring prompt = summary + L"\r\n\r\n" + theApp.m_str_table.LoadText(L"MSG_ONLINE_ASK_AUTO_MATCH");
        if (MessageBoxW(prompt.c_str(), nullptr, MB_ICONQUESTION | MB_YESNO) == IDYES)
        {
            m_request_auto_match = true;
            EndDialog(IDOK);
            return 0;
        }
    }
    else
    {
        MessageBoxW(summary.c_str(), nullptr, MB_ICONINFORMATION | MB_OK);
    }
    return 0;
}
