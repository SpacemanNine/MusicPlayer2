#include "stdafx.h"
#include "OnlineSyncRefreshDlg.h"
#include "MusicPlayer2.h"
#include "Player.h"
#include "MusicPlayerCmdHelper.h"
#include "FilePathHelper.h"
#include <algorithm>
#include <ctime>

namespace
{
    std::vector<BYTE> BuildRefreshDialogTemplate(DWORD style, short cx_dlu, short cy_dlu)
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

    void CreateRefreshDialogFont(CFont& font)
    {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
            font.CreateFontIndirectW(&ncm.lfMessageFont);
        else
            font.CreateStockObject(DEFAULT_GUI_FONT);
    }

    std::wstring FormatNowTimePrefix()
    {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t buf[32]{};
        swprintf_s(buf, L"[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
        return buf;
    }
}

COnlineSyncRefreshDlg::COnlineSyncRefreshDlg(const std::wstring& local_playlist_path, CWnd* pParent)
    : m_local_playlist_path(local_playlist_path)
{
    m_has_cfg = COnlinePlaylistSyncMgr::GetInstance().FindSyncedPlaylistByLocalPath(local_playlist_path, m_cfg);

    m_dlg_template = BuildRefreshDialogTemplate(
        WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        300, 190);
    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_dlg_template.data()), pParent);
}

COnlineSyncRefreshDlg::~COnlineSyncRefreshDlg()
{
    JoinWorkerIfNeeded();
}

BEGIN_MESSAGE_MAP(COnlineSyncRefreshDlg, CDialog)
    ON_WM_DESTROY()
    ON_BN_CLICKED(IDC_ONLINE_REF_AUTO_MATCH, &COnlineSyncRefreshDlg::OnBtnAutoMatch)
    ON_BN_CLICKED(IDC_ONLINE_REF_RETRY, &COnlineSyncRefreshDlg::OnBtnRetry)
    ON_BN_CLICKED(IDC_ONLINE_REF_CLOSE, &COnlineSyncRefreshDlg::OnBtnClose)
    ON_MESSAGE(WM_REFRESH_PROGRESS, &COnlineSyncRefreshDlg::OnRefreshProgress)
    ON_MESSAGE(WM_REFRESH_DONE, &COnlineSyncRefreshDlg::OnRefreshDone)
END_MESSAGE_MAP()

BOOL COnlineSyncRefreshDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    CreateRefreshDialogFont(m_font);
    SetFont(&m_font);

    SetWindowTextW(theApp.m_str_table.LoadText(L"TITLE_ONLINE_REFRESH_PROGRESS").c_str());

    const int margin = theApp.DPI(16);
    const int gap = theApp.DPI(8);
    const int dlg_w = theApp.DPI(580);
    const int dlg_h = theApp.DPI(360);
    const int header_h = theApp.DPI(22);
    const int stage_h = theApp.DPI(20);
    const int percent_w = theApp.DPI(52);
    const int prog_h = theApp.DPI(18);
    const int btn_h = theApp.DPI(28);

    CRect rc(0, 0, dlg_w, dlg_h);
    AdjustWindowRectEx(&rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOMOVE);
    CenterWindow(GetParent());

    std::wstring pl_name = (m_has_cfg && !m_cfg.name.empty())
        ? m_cfg.name
        : CFilePathHelper(m_local_playlist_path).GetFileNameWithoutExtension();
    std::wstring provider = (m_has_cfg && !m_cfg.provider.empty()) ? m_cfg.provider : L"ncm-cli";
    std::wstring header_txt = theApp.m_str_table.LoadTextFormat(L"TXT_ONLINE_REFRESH_PLAYLIST_INFO", { pl_name, provider });

    int y = margin;
    m_static_header.Create(header_txt.c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
        CRect(margin, y, dlg_w - margin, y + header_h), this, IDC_ONLINE_REF_HEADER);
    m_static_header.SetFont(&m_font);
    y += header_h + gap;

    m_static_stage.Create(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_PREPARING").c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
        CRect(margin, y, dlg_w - margin - percent_w - gap, y + stage_h), this, IDC_ONLINE_REF_STAGE);
    m_static_stage.SetFont(&m_font);

    m_static_percent.Create(L"0%",
        WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE | SS_NOPREFIX,
        CRect(dlg_w - margin - percent_w, y, dlg_w - margin, y + stage_h), this, IDC_ONLINE_REF_PERCENT);
    m_static_percent.SetFont(&m_font);
    y += stage_h + theApp.DPI(6);

    m_progress.Create(WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        CRect(margin, y, dlg_w - margin, y + prog_h), this, IDC_ONLINE_REF_PROGRESS);
    m_progress.SetRange(0, 100);
    m_progress.SetPos(0);
    y += prog_h + theApp.DPI(10);

    const int btn_y = dlg_h - margin - btn_h;
    const int log_bottom = btn_y - theApp.DPI(12);

    m_edit_log.Create(
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        CRect(margin, y, dlg_w - margin, log_bottom), this, IDC_ONLINE_REF_LOG);
    m_edit_log.SetFont(&m_font);

    const int w_match = theApp.DPI(150);
    const int w_retry = theApp.DPI(86);
    const int w_close = theApp.DPI(92);

    m_btn_auto_match.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_AUTO_MATCH_NOW").c_str(),
        WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(margin, btn_y, margin + w_match, btn_y + btn_h), this, IDC_ONLINE_REF_AUTO_MATCH);
    m_btn_auto_match.SetFont(&m_font);
    m_btn_auto_match.ShowWindow(SW_HIDE);

    m_btn_retry.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_REFRESH_RETRY").c_str(),
        WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(dlg_w - margin - w_close - gap - w_retry, btn_y, dlg_w - margin - w_close - gap, btn_y + btn_h),
        this, IDC_ONLINE_REF_RETRY);
    m_btn_retry.SetFont(&m_font);
    m_btn_retry.ShowWindow(SW_HIDE);

    m_btn_close.Create(theApp.m_str_table.LoadText(L"TXT_CANCEL").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        CRect(dlg_w - margin - w_close, btn_y, dlg_w - margin, btn_y + btn_h),
        this, IDC_ONLINE_REF_CLOSE);
    m_btn_close.SetFont(&m_font);

    StartRefreshWorker();
    return TRUE;
}

void COnlineSyncRefreshDlg::JoinWorkerIfNeeded()
{
    m_cancel_requested.store(true);
    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

void COnlineSyncRefreshDlg::OnDestroy()
{
    JoinWorkerIfNeeded();
    CDialog::OnDestroy();
}

void COnlineSyncRefreshDlg::AppendLogLine(const std::wstring& line)
{
    if (line.empty() || !::IsWindow(m_edit_log.GetSafeHwnd()))
        return;

    std::wstring formatted = FormatNowTimePrefix() + line + L"\r\n";
    int len = m_edit_log.GetWindowTextLengthW();
    m_edit_log.SetSel(len, len);
    m_edit_log.ReplaceSel(formatted.c_str(), FALSE);
}

void COnlineSyncRefreshDlg::StartRefreshWorker()
{
    if (m_running.load())
        return;
    JoinWorkerIfNeeded();

    m_running.store(true);
    m_cancel_requested.store(false);
    m_succeeded = false;
    m_request_auto_match = false;
    m_stats = OnlineSyncMergeStats{};

    m_progress.SetPos(0);
    m_static_percent.SetWindowTextW(L"0%");
    m_static_stage.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_PREPARING").c_str());
    m_edit_log.SetWindowTextW(L"");
    m_btn_auto_match.ShowWindow(SW_HIDE);
    m_btn_retry.ShowWindow(SW_HIDE);
    m_btn_close.EnableWindow(TRUE);
    m_btn_close.SetWindowTextW(theApp.m_str_table.LoadText(L"TXT_CANCEL").c_str());

    HWND hwnd = GetSafeHwnd();
    std::wstring pl_path = m_local_playlist_path;
    m_worker = std::thread([this, hwnd, pl_path]() {
        auto* payload = new RefreshResultPayload();
        payload->ok = COnlinePlaylistSyncMgr::GetInstance().RefreshSyncedPlaylistDetailed(
            pl_path,
            payload->stats,
            payload->err_msg,
            [hwnd](const OnlineSyncProgressEvent& ev) {
                auto* ev_copy = new OnlineSyncProgressEvent(ev);
                if (!::IsWindow(hwnd) || !::PostMessageW(hwnd, WM_REFRESH_PROGRESS, 0, reinterpret_cast<LPARAM>(ev_copy)))
                {
                    delete ev_copy;
                }
            },
            &m_cancel_requested);
        payload->canceled = m_cancel_requested.load();

        if (!::IsWindow(hwnd) || !::PostMessageW(hwnd, WM_REFRESH_DONE, 0, reinterpret_cast<LPARAM>(payload)))
        {
            delete payload;
        }
    });
}

LRESULT COnlineSyncRefreshDlg::OnRefreshProgress(WPARAM wParam, LPARAM lParam)
{
    auto* ev = reinterpret_cast<OnlineSyncProgressEvent*>(lParam);
    if (ev != nullptr)
    {
        if (ev->percent >= 0 && ev->percent <= 100)
        {
            m_progress.SetPos(ev->percent);
            std::wstring pct = std::to_wstring(ev->percent) + L"%";
            m_static_percent.SetWindowTextW(pct.c_str());
        }
        if (!ev->stage_text.empty() && !m_cancel_requested.load())
        {
            m_static_stage.SetWindowTextW(ev->stage_text.c_str());
        }
        if (!ev->log_line.empty())
        {
            AppendLogLine(ev->log_line);
        }
        delete ev;
    }
    return 0;
}

LRESULT COnlineSyncRefreshDlg::OnRefreshDone(WPARAM wParam, LPARAM lParam)
{
    auto* payload = reinterpret_cast<RefreshResultPayload*>(lParam);
    m_running.store(false);

    if (m_worker.joinable())
        m_worker.join();

    if (payload != nullptr)
    {
        m_succeeded = payload->ok;
        m_stats = payload->stats;

        if (payload->ok)
        {
            m_progress.SetPos(100);
            m_static_percent.SetWindowTextW(L"100%");
            m_static_stage.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_DONE").c_str());

            int unbound_cnt = (std::max)(0, m_stats.total_remote_count - m_stats.already_bound_count);
            std::wstring summary = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_SYNC_SUMMARY",
                { 1, m_stats.added_count, m_stats.updated_count, m_stats.removed_placeholder_count, m_stats.preserved_local_count, unbound_cnt });
            AppendLogLine(summary);

            // 刷新正在播放列表和媒体库标签页
            if (CPlayer::GetInstance().IsPlaylistMode()
                && COnlineTrackManager::NormalizeLocalPathForCompare(CPlayer::GetInstance().GetPlaylistPath())
                    == COnlineTrackManager::NormalizeLocalPathForCompare(m_local_playlist_path))
            {
                CPlayer::GetInstance().ReloadPlaylist(MR_MIN_REQUIRED, false);
            }
            CMusicPlayerCmdHelper::RefreshMediaTabData(CMusicPlayerCmdHelper::ML_PLAYLIST);

            if (unbound_cnt > 0)
            {
                m_btn_auto_match.ShowWindow(SW_SHOW);
                m_btn_auto_match.EnableWindow(TRUE);
            }
            m_btn_close.SetWindowTextW(theApp.m_str_table.LoadText(L"BTN_ONLINE_REFRESH_DONE").c_str());
            m_btn_close.EnableWindow(TRUE);
        }
        else if (payload->canceled)
        {
            m_static_stage.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED").c_str());
            AppendLogLine(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED"));
            m_btn_retry.ShowWindow(SW_SHOW);
            m_btn_retry.EnableWindow(TRUE);
            m_btn_close.SetWindowTextW(theApp.m_str_table.LoadText(L"BTN_ONLINE_CLOSE").c_str());
            m_btn_close.EnableWindow(TRUE);
        }
        else
        {
            m_static_stage.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_FAILED").c_str());
            AppendLogLine(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_FAILED") + L" " + payload->err_msg);
            m_btn_retry.ShowWindow(SW_SHOW);
            m_btn_retry.EnableWindow(TRUE);
            m_btn_close.SetWindowTextW(theApp.m_str_table.LoadText(L"BTN_ONLINE_CLOSE").c_str());
            m_btn_close.EnableWindow(TRUE);
        }

        delete payload;
    }
    return 0;
}

void COnlineSyncRefreshDlg::OnBtnAutoMatch()
{
    if (m_running.load())
        return;
    m_request_auto_match = true;
    EndDialog(IDOK);
}

void COnlineSyncRefreshDlg::OnBtnRetry()
{
    if (m_running.load())
        return;
    StartRefreshWorker();
}

void COnlineSyncRefreshDlg::OnBtnClose()
{
    OnCancel();
}

void COnlineSyncRefreshDlg::OnCancel()
{
    if (m_running.load())
    {
        if (!m_cancel_requested.exchange(true))
        {
            m_static_stage.SetWindowTextW(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELING").c_str());
            AppendLogLine(theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELING"));
            m_btn_close.EnableWindow(FALSE);
        }
        return;
    }
    EndDialog(m_succeeded ? IDOK : IDCANCEL);
}
