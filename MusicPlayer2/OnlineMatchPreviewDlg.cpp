#include "stdafx.h"
#include "OnlineMatchPreviewDlg.h"
#include "OnlineBindMediaLibDlg.h"
#include "OnlineTrackManager.h"
#include "OnlinePlaylistSync.h"
#include "SongDataManager.h"
#include "FilterHelper.h"
#include "FilePathHelper.h"
#include "MusicPlayer2.h"
#include <algorithm>

namespace
{
    std::vector<BYTE> BuildMatchDialogTemplate(DWORD style, short cx_dlu, short cy_dlu)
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

    void CreateMatchDialogFont(CFont& font)
    {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
            font.CreateFontIndirectW(&ncm.lfMessageFont);
        else
            font.CreateStockObject(DEFAULT_GUI_FONT);
    }
}

COnlineMatchPreviewDlg::COnlineMatchPreviewDlg(std::vector<OnlineTrackMatchEntry> entries, CWnd* pParent)
    : m_entries(std::move(entries))
{
    // 高分候选排前，方便用户快速预览
    std::stable_sort(m_entries.begin(), m_entries.end(),
        [](const OnlineTrackMatchEntry& a, const OnlineTrackMatchEntry& b) {
            return a.GetTopScore() > b.GetTopScore();
        });

    m_dlg_template = BuildMatchDialogTemplate(
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | DS_CENTER,
        540, 280);
    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_dlg_template.data()), pParent);
}

COnlineMatchPreviewDlg::~COnlineMatchPreviewDlg()
{
}

BEGIN_MESSAGE_MAP(COnlineMatchPreviewDlg, CDialog)
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
    ON_BN_CLICKED(IDC_BTN_NEXT_CANDIDATE, &COnlineMatchPreviewDlg::OnBtnNextCandidate)
    ON_BN_CLICKED(IDC_BTN_BROWSE_LOCAL, &COnlineMatchPreviewDlg::OnBtnBrowseLocal)
    ON_BN_CLICKED(IDC_BTN_CHECK_HIGH, &COnlineMatchPreviewDlg::OnBtnCheckHigh)
    ON_BN_CLICKED(IDC_BTN_CHECK_THRESHOLD, &COnlineMatchPreviewDlg::OnBtnCheckByThreshold)
    ON_BN_CLICKED(IDC_BTN_APPLY, &COnlineMatchPreviewDlg::OnBtnApply)
    ON_NOTIFY(NM_DBLCLK, IDC_LIST_MATCHES, &COnlineMatchPreviewDlg::OnDblClkList)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_LIST_MATCHES, &COnlineMatchPreviewDlg::OnItemChangedList)
END_MESSAGE_MAP()

BOOL COnlineMatchPreviewDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg != nullptr && pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN)
    {
        if (GetFocus() == &m_edit_threshold)
        {
            OnBtnCheckByThreshold();
            return TRUE;
        }
    }
    return CDialog::PreTranslateMessage(pMsg);
}

BOOL COnlineMatchPreviewDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    CreateMatchDialogFont(m_font);
    SetFont(&m_font);

    SetWindowTextW(theApp.m_str_table.LoadText(L"TITLE_ONLINE_MATCH_PREVIEW").c_str());

    int dlg_w = theApp.DPI(1120);
    int dlg_h = theApp.DPI(560);

    // 限制初始窗口不超过当前显示器工作区（高 DPI 小屏笔记本不溢出）
    HMONITOR hMon = MonitorFromWindow(GetParent() ? GetParent()->GetSafeHwnd() : GetSafeHwnd(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi))
    {
        int max_w = (mi.rcWork.right - mi.rcWork.left) - theApp.DPI(40);
        int max_h = (mi.rcWork.bottom - mi.rcWork.top) - theApp.DPI(40);
        if (max_w > theApp.DPI(780) && dlg_w > max_w)
            dlg_w = max_w;
        if (max_h > theApp.DPI(420) && dlg_h > max_h)
            dlg_h = max_h;
    }

    CRect rc(0, 0, dlg_w, dlg_h);
    AdjustWindowRectEx(&rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOMOVE);
    CenterWindow(GetParent());

    m_summary.Create(L"", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX,
        CRect(0, 0, 10, 10), this, IDC_STATIC_SUMMARY);
    m_summary.SetFont(&m_font);

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        CRect(0, 0, 10, 10), this, IDC_LIST_MATCHES);
    m_list.SetFont(&m_font);
    m_list.SetExtendedStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    // 10 列对比布局：匹配度居首，随后按 标题 / 艺术家 / 专辑 / 时长 成对并列，最后为路径（允许横向滚动）
    m_list.InsertColumn(0, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_SCORE").c_str(), LVCFMT_LEFT, theApp.DPI(150));
    m_list.InsertColumn(1, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_ONLINE_TITLE").c_str(), LVCFMT_LEFT, theApp.DPI(180));
    m_list.InsertColumn(2, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_LOCAL_TITLE").c_str(), LVCFMT_LEFT, theApp.DPI(180));
    m_list.InsertColumn(3, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_ONLINE_ARTIST").c_str(), LVCFMT_LEFT, theApp.DPI(130));
    m_list.InsertColumn(4, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_LOCAL_ARTIST").c_str(), LVCFMT_LEFT, theApp.DPI(130));
    m_list.InsertColumn(5, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_ONLINE_ALBUM").c_str(), LVCFMT_LEFT, theApp.DPI(150));
    m_list.InsertColumn(6, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_LOCAL_ALBUM").c_str(), LVCFMT_LEFT, theApp.DPI(150));
    m_list.InsertColumn(7, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_ONLINE_DURATION").c_str(), LVCFMT_RIGHT, theApp.DPI(72));
    m_list.InsertColumn(8, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_LOCAL_DURATION").c_str(), LVCFMT_RIGHT, theApp.DPI(72));
    m_list.InsertColumn(9, theApp.m_str_table.LoadText(L"TXT_PATH").c_str(), LVCFMT_LEFT, theApp.DPI(260));

    // 底部按钮区控件
    m_btn_next_cand.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_NEXT_CANDIDATE").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDC_BTN_NEXT_CANDIDATE);
    m_btn_next_cand.SetFont(&m_font);

    m_btn_browse.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_BROWSE_LOCAL").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDC_BTN_BROWSE_LOCAL);
    m_btn_browse.SetFont(&m_font);

    m_btn_check_high.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_CHECK_HIGH").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDC_BTN_CHECK_HIGH);
    m_btn_check_high.SetFont(&m_font);

    m_static_threshold.Create(theApp.m_str_table.LoadText(L"TXT_ONLINE_THRESHOLD_LABEL").c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_RIGHT | SS_NOPREFIX,
        CRect(0, 0, 10, 10), this, IDC_STATIC_THRESHOLD);
    m_static_threshold.SetFont(&m_font);

    m_edit_threshold.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER,
        CRect(0, 0, 10, 10), this, IDC_EDIT_THRESHOLD);
    m_edit_threshold.SetFont(&m_font);
    m_edit_threshold.SetLimitText(3);
    m_edit_threshold.SetWindowTextW(std::to_wstring(COnlineTrackMatcher::HIGH_CONFIDENCE_THRESHOLD).c_str());

    m_static_percent.Create(L"%", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX,
        CRect(0, 0, 10, 10), this, IDC_STATIC_PERCENT);
    m_static_percent.SetFont(&m_font);

    m_btn_check_threshold.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_CHECK_THRESHOLD").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDC_BTN_CHECK_THRESHOLD);
    m_btn_check_threshold.SetFont(&m_font);

    m_btn_apply.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_APPLY_BINDINGS").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDC_BTN_APPLY);
    m_btn_apply.SetFont(&m_font);

    m_btn_cancel.Create(theApp.m_str_table.LoadText(L"TXT_CANCEL").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 10, 10), this, IDCANCEL);
    m_btn_cancel.SetFont(&m_font);

    CRect client_rc;
    GetClientRect(&client_rc);
    LayoutControls(client_rc.Width(), client_rc.Height());

    m_populating = true;
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        m_list.InsertItem(static_cast<int>(i), L"");
        RefreshRow(static_cast<int>(i));
    }
    m_populating = false;
    UpdateSummaryText();

    return TRUE;
}

void COnlineMatchPreviewDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialog::OnSize(nType, cx, cy);
    if (nType != SIZE_MINIMIZED && cx > 0 && cy > 0)
    {
        LayoutControls(cx, cy);
    }
}

void COnlineMatchPreviewDlg::OnGetMinMaxInfo(MINMAXINFO* lpMMI)
{
    CDialog::OnGetMinMaxInfo(lpMMI);
    if (lpMMI != nullptr)
    {
        lpMMI->ptMinTrackSize.x = theApp.DPI(820);
        lpMMI->ptMinTrackSize.y = theApp.DPI(420);
    }
}

void COnlineMatchPreviewDlg::LayoutControls(int cx, int cy)
{
    if (!::IsWindow(m_list.GetSafeHwnd()))
        return;

    const int margin = theApp.DPI(14);
    const int gap = theApp.DPI(8);
    const int summary_h = theApp.DPI(24);
    const int btn_h = theApp.DPI(28);
    const int edit_h = theApp.DPI(24);

    m_summary.MoveWindow(margin, margin, (std::max)(100, cx - margin * 2), summary_h);

    const int list_top = margin + summary_h + theApp.DPI(8);
    const int btn_y = cy - margin - btn_h;
    const int list_bottom = (std::max)(list_top + theApp.DPI(100), btn_y - theApp.DPI(10));
    m_list.MoveWindow(margin, list_top, (std::max)(100, cx - margin * 2), list_bottom - list_top);

    int x = margin;
    const int w_next = theApp.DPI(96);
    const int w_browse = theApp.DPI(104);
    const int w_high = theApp.DPI(106);
    const int w_thresh_lbl = theApp.DPI(66);
    const int w_thresh_edit = theApp.DPI(44);
    const int w_percent = theApp.DPI(18);
    const int w_thresh_btn = theApp.DPI(112);
    const int w_apply = theApp.DPI(112);
    const int w_cancel = theApp.DPI(78);

    m_btn_next_cand.MoveWindow(x, btn_y, w_next, btn_h);
    x += w_next + gap;

    m_btn_browse.MoveWindow(x, btn_y, w_browse, btn_h);
    x += w_browse + gap;

    m_btn_check_high.MoveWindow(x, btn_y, w_high, btn_h);
    x += w_high + theApp.DPI(12);

    m_static_threshold.MoveWindow(x, btn_y, w_thresh_lbl, btn_h);
    x += w_thresh_lbl + theApp.DPI(4);

    const int edit_y = btn_y + (btn_h - edit_h) / 2;
    m_edit_threshold.MoveWindow(x, edit_y, w_thresh_edit, edit_h);
    x += w_thresh_edit + theApp.DPI(2);

    m_static_percent.MoveWindow(x, btn_y, w_percent, btn_h);
    x += w_percent + theApp.DPI(4);

    m_btn_check_threshold.MoveWindow(x, btn_y, w_thresh_btn, btn_h);

    m_btn_apply.MoveWindow(cx - margin - w_cancel - gap - w_apply, btn_y, w_apply, btn_h);
    m_btn_cancel.MoveWindow(cx - margin - w_cancel, btn_y, w_cancel, btn_h);
}

int COnlineMatchPreviewDlg::GetSelectedRow() const
{
    POSITION pos = m_list.GetFirstSelectedItemPosition();
    if (pos == nullptr)
        return -1;
    return m_list.GetNextSelectedItem(pos);
}

void COnlineMatchPreviewDlg::RefreshRow(int row)
{
    if (row < 0 || row >= static_cast<int>(m_entries.size()))
        return;

    const auto& entry = m_entries[row];
    std::wstring online_title = !entry.online_song.title.empty() ? entry.online_song.title : entry.online_song.GetTitle();
    std::wstring online_artist = !entry.online_song.artist.empty() ? entry.online_song.artist : L"-";
    std::wstring online_album = !entry.online_song.album.empty() ? entry.online_song.album : L"-";
    std::wstring online_dur = entry.online_song.length().isZero()
        ? L"-"
        : entry.online_song.length().toString();

    std::wstring score_disp;
    std::wstring local_title = L"-";
    std::wstring local_artist = L"-";
    std::wstring local_album = L"-";
    std::wstring local_dur = L"-";
    std::wstring local_path;

    auto fill_local_from_song = [&](const SongInfo& s, const std::wstring& path_fallback, int cue_fallback) {
        if (!s.title.empty())
        {
            local_title = s.title;
        }
        else
        {
            CFilePathHelper fph(path_fallback.empty() ? s.file_path : path_fallback);
            local_title = fph.GetFileName();
            int cue = s.is_cue ? s.track : cue_fallback;
            if (cue > 0)
                local_title += L" [CUE #" + std::to_wstring(cue) + L"]";
        }
        local_artist = !s.artist.empty() ? s.artist : L"-";
        local_album = !s.album.empty() ? s.album : L"-";
        local_dur = s.length().isZero() ? L"-" : s.length().toString();
        local_path = !path_fallback.empty() ? path_fallback : s.file_path;
    };

    if (!entry.manual_local_path.empty())
    {
        score_disp = theApp.m_str_table.LoadText(L"TXT_ONLINE_MATCH_MANUAL");
        SongInfo key_song;
        key_song.file_path = entry.manual_local_path;
        if (entry.manual_cue_track > 0)
        {
            key_song.is_cue = true;
            key_song.track = entry.manual_cue_track;
        }
        SongInfo lib_song = CSongDataManager::GetInstance().GetSongInfo3(key_song);
        fill_local_from_song(lib_song, entry.manual_local_path, entry.manual_cue_track);
    }
    else if (entry.selected_candidate >= 0 && entry.selected_candidate < static_cast<int>(entry.candidates.size()))
    {
        const auto& cand = entry.candidates[entry.selected_candidate];
        score_disp = std::to_wstring(cand.score) + L"%";
        if (!cand.reason.empty())
            score_disp += L" (" + cand.reason + L")";
        if (entry.candidates.size() > 1)
            score_disp += L" [" + std::to_wstring(entry.selected_candidate + 1) + L"/" + std::to_wstring(entry.candidates.size()) + L"]";

        fill_local_from_song(cand.local_song, cand.local_song.file_path, cand.local_song.is_cue ? cand.local_song.track : 0);
    }
    else
    {
        score_disp = theApp.m_str_table.LoadText(L"TXT_ONLINE_MATCH_NONE");
    }

    m_list.SetItemText(row, 0, score_disp.c_str());
    m_list.SetItemText(row, 1, online_title.c_str());
    m_list.SetItemText(row, 2, local_title.c_str());
    m_list.SetItemText(row, 3, online_artist.c_str());
    m_list.SetItemText(row, 4, local_artist.c_str());
    m_list.SetItemText(row, 5, online_album.c_str());
    m_list.SetItemText(row, 6, local_album.c_str());
    m_list.SetItemText(row, 7, online_dur.c_str());
    m_list.SetItemText(row, 8, local_dur.c_str());
    m_list.SetItemText(row, 9, local_path.c_str());

    m_list.SetCheck(row, (entry.checked && entry.HasLocalSelection()) ? TRUE : FALSE);
}

void COnlineMatchPreviewDlg::UpdateSummaryText()
{
    int high_cnt = 0;
    int cand_cnt = 0;
    int checked_cnt = 0;
    for (const auto& e : m_entries)
    {
        int s = e.GetTopScore();
        if (s >= COnlineTrackMatcher::HIGH_CONFIDENCE_THRESHOLD)
            high_cnt++;
        else if (e.HasLocalSelection())
            cand_cnt++;
        if (e.checked && e.HasLocalSelection())
            checked_cnt++;
    }
    std::wstring txt = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_MATCH_SUMMARY",
        { m_entries.size(), high_cnt, cand_cnt, checked_cnt });
    m_summary.SetWindowTextW(txt.c_str());
}

void COnlineMatchPreviewDlg::OnBtnNextCandidate()
{
    int row = GetSelectedRow();
    if (row < 0 || row >= static_cast<int>(m_entries.size()))
        return;

    auto& entry = m_entries[row];
    if (entry.candidates.empty())
        return;

    entry.manual_local_path.clear();
    entry.manual_cue_track = 0;
    entry.manual_display_name.clear();
    entry.selected_candidate = (entry.selected_candidate + 1) % static_cast<int>(entry.candidates.size());
    entry.checked = true;

    m_populating = true;
    RefreshRow(row);
    m_populating = false;
    UpdateSummaryText();
}

void COnlineMatchPreviewDlg::OnBtnBrowseLocal()
{
    int row = GetSelectedRow();
    if (row < 0 || row >= static_cast<int>(m_entries.size()))
        return;

    COnlineBindMediaLibDlg dlg(m_entries[row].online_song, this);
    if (dlg.DoModal() != IDOK)
        return;

    const std::wstring& picked = dlg.GetSelectedLocalPath();
    if (picked.empty())
        return;

    m_entries[row].manual_local_path = picked;
    m_entries[row].manual_cue_track = dlg.GetSelectedCueTrack();
    m_entries[row].manual_display_name = dlg.GetSelectedDisplayName();
    m_entries[row].checked = true;

    m_populating = true;
    RefreshRow(row);
    m_populating = false;
    UpdateSummaryText();
}

void COnlineMatchPreviewDlg::OnBtnCheckHigh()
{
    m_edit_threshold.SetWindowTextW(std::to_wstring(COnlineTrackMatcher::HIGH_CONFIDENCE_THRESHOLD).c_str());
    m_populating = true;
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        bool is_high = m_entries[i].HasLocalSelection() && m_entries[i].GetTopScore() >= COnlineTrackMatcher::HIGH_CONFIDENCE_THRESHOLD;
        m_entries[i].checked = is_high;
        m_list.SetCheck(static_cast<int>(i), is_high ? TRUE : FALSE);
    }
    m_populating = false;
    UpdateSummaryText();
}

void COnlineMatchPreviewDlg::OnBtnCheckByThreshold()
{
    CString str_val;
    m_edit_threshold.GetWindowTextW(str_val);
    str_val.Trim();
    if (str_val.IsEmpty())
        return;

    int threshold = _wtoi(str_val.GetString());
    if (threshold < 0)
        threshold = 0;
    else if (threshold > 100)
    {
        threshold = 100;
        m_edit_threshold.SetWindowTextW(L"100");
    }

    m_populating = true;
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        bool should_check = m_entries[i].HasLocalSelection() && m_entries[i].GetTopScore() >= threshold;
        m_entries[i].checked = should_check;
        m_list.SetCheck(static_cast<int>(i), should_check ? TRUE : FALSE);
    }
    m_populating = false;
    UpdateSummaryText();
}

void COnlineMatchPreviewDlg::OnBtnApply()
{
    m_applied_count = 0;
    auto& online_mgr = COnlineTrackManager::GetInstance();
    std::vector<std::pair<std::wstring, SongInfo>> splits;
    for (const auto& entry : m_entries)
    {
        if (!entry.checked || !entry.HasLocalSelection())
            continue;
        std::wstring local_path = entry.GetSelectedLocalPath();
        if (local_path.empty())
            continue;
        int new_cue = entry.GetSelectedCueTrack();
        OnlineTrackBinding old_binding;
        if (online_mgr.GetBinding(entry.online_song.file_path, old_binding) && !old_binding.local_path.empty())
        {
            bool same_target =
                COnlineTrackManager::NormalizeLocalPathForCompare(old_binding.local_path) == COnlineTrackManager::NormalizeLocalPathForCompare(local_path)
                && (old_binding.cue_track > 0 ? old_binding.cue_track : 0) == (new_cue > 0 ? new_cue : 0);
            if (!same_target)
            {
                splits.emplace_back(entry.online_song.file_path, online_mgr.BuildLocalSongFromBinding(old_binding));
            }
        }
        std::string bind_type = entry.manual_local_path.empty() ? "auto" : "manual";
        online_mgr.SetBinding(
            entry.online_song.file_path,
            local_path,
            new_cue,
            bind_type);
        m_applied_count++;
    }
    if (m_applied_count > 0)
    {
        COnlinePlaylistSyncMgr::GetInstance().PropagateBindingChangesToLocalPlaylists(splits, true);
    }
    EndDialog(IDOK);
}

void COnlineMatchPreviewDlg::OnDblClkList(NMHDR* pNMHDR, LRESULT* pResult)
{
    OnBtnBrowseLocal();
    *pResult = 0;
}

void COnlineMatchPreviewDlg::OnItemChangedList(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    if (!m_populating && pNMLV != nullptr && (pNMLV->uChanged & LVIF_STATE))
    {
        int row = pNMLV->iItem;
        if (row >= 0 && row < static_cast<int>(m_entries.size()))
        {
            BOOL is_checked = m_list.GetCheck(row);
            if (is_checked && !m_entries[row].HasLocalSelection())
            {
                // 未匹配到文件的行不能直接勾选，先清除勾选状态
                m_populating = true;
                m_list.SetCheck(row, FALSE);
                m_populating = false;
                m_entries[row].checked = false;
            }
            else
            {
                m_entries[row].checked = (is_checked != FALSE);
            }
            UpdateSummaryText();
        }
    }
    *pResult = 0;
}
