#include "stdafx.h"
#include "OnlineBindMediaLibDlg.h"
#include "OnlineTrackManager.h"
#include "OnlineTrackMatcher.h"
#include "SongDataManager.h"
#include "FilePathHelper.h"
#include "FilterHelper.h"
#include "Common.h"
#include "MusicPlayer2.h"
#include <algorithm>

namespace
{
    std::vector<BYTE> BuildBindMediaLibDialogTemplate(DWORD style, short cx_dlu, short cy_dlu)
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

    void CreateBindMediaLibDialogFont(CFont& font)
    {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
            font.CreateFontIndirectW(&ncm.lfMessageFont);
        else
            font.CreateStockObject(DEFAULT_GUI_FONT);
    }

    std::vector<std::wstring> SplitWhitespaceTokens(const std::wstring& input)
    {
        std::vector<std::wstring> tokens;
        std::wstring cur;
        for (wchar_t ch : input)
        {
            if (iswspace(ch))
            {
                if (!cur.empty())
                {
                    tokens.push_back(std::move(cur));
                    cur.clear();
                }
            }
            else
            {
                cur.push_back(ch);
            }
        }
        if (!cur.empty())
            tokens.push_back(std::move(cur));
        return tokens;
    }
}

COnlineBindMediaLibDlg::COnlineBindMediaLibDlg(const SongInfo& online_song, CWnd* pParent)
    : m_online_song(online_song)
{
    m_dlg_template = BuildBindMediaLibDialogTemplate(
        WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        420, 260);
    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_dlg_template.data()), pParent);
}

COnlineBindMediaLibDlg::~COnlineBindMediaLibDlg()
{
}

BEGIN_MESSAGE_MAP(COnlineBindMediaLibDlg, CDialog)
    ON_EN_CHANGE(IDC_ONLINE_BIND_SEARCH, &COnlineBindMediaLibDlg::OnSearchChanged)
    ON_BN_CLICKED(IDC_ONLINE_BIND_CLEAR, &COnlineBindMediaLibDlg::OnBtnClearSearch)
    ON_BN_CLICKED(IDC_ONLINE_BIND_BROWSE_FILE, &COnlineBindMediaLibDlg::OnBtnBrowseFile)
    ON_BN_CLICKED(IDC_ONLINE_BIND_OK, &COnlineBindMediaLibDlg::OnBtnBindSelected)
    ON_NOTIFY(NM_DBLCLK, IDC_ONLINE_BIND_LIST, &COnlineBindMediaLibDlg::OnDblClkList)
    ON_NOTIFY(LVN_GETDISPINFO, IDC_ONLINE_BIND_LIST, &COnlineBindMediaLibDlg::OnGetDispInfo)
    ON_NOTIFY(LVN_COLUMNCLICK, IDC_ONLINE_BIND_LIST, &COnlineBindMediaLibDlg::OnColumnClick)
END_MESSAGE_MAP()

BOOL COnlineBindMediaLibDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    CreateBindMediaLibDialogFont(m_font);
    SetFont(&m_font);

    SetWindowTextW(theApp.m_str_table.LoadText(L"TITLE_ONLINE_BIND_MEDIALIB").c_str());

    const int margin = theApp.DPI(14);
    const int gap = theApp.DPI(8);
    const int dlg_w = theApp.DPI(840);
    const int dlg_h = theApp.DPI(540);
    const int target_h = theApp.DPI(22);
    const int search_h = theApp.DPI(26);
    const int btn_h = theApp.DPI(28);
    const int clear_w = theApp.DPI(64);

    CRect rc(0, 0, dlg_w, dlg_h);
    AdjustWindowRectEx(&rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOMOVE);
    CenterWindow(GetParent());

    // 顶部展示待关联的在线占位曲目信息
    std::wstring target_disp = m_online_song.GetArtist() + L" - " + m_online_song.GetTitle();
    if (!m_online_song.album.empty())
        target_disp += L" (" + m_online_song.album + L")";
    if (!m_online_song.length().isZero())
        target_disp += L" [" + m_online_song.length().toString() + L"]";
    std::wstring target_label = theApp.m_str_table.LoadTextFormat(L"TXT_ONLINE_BIND_TARGET", { target_disp });

    m_static_target.Create(target_label.c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
        CRect(margin, margin, dlg_w - margin, margin + target_h), this, IDC_ONLINE_BIND_TARGET);
    m_static_target.SetFont(&m_font);

    // 搜索框行
    const int search_y = margin + target_h + gap;
    m_edit_search.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
        CRect(margin, search_y, dlg_w - margin - clear_w - gap, search_y + search_h), this, IDC_ONLINE_BIND_SEARCH);
    m_edit_search.SetFont(&m_font);
    m_edit_search.SetCueBanner(theApp.m_str_table.LoadText(L"TXT_ONLINE_MEDIALIB_SEARCH_HINT").c_str(), TRUE);

    m_btn_clear.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_CLEAR_SEARCH").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(dlg_w - margin - clear_w, search_y, dlg_w - margin, search_y + search_h), this, IDC_ONLINE_BIND_CLEAR);
    m_btn_clear.SetFont(&m_font);

    // 虚拟列表控件（海量媒体库下实时搜索不卡顿）
    const int list_top = search_y + search_h + gap;
    const int btn_y = dlg_h - margin - btn_h;
    const int list_bottom = btn_y - theApp.DPI(10);

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA,
        CRect(margin, list_top, dlg_w - margin, list_bottom), this, IDC_ONLINE_BIND_LIST);
    m_list.SetFont(&m_font);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);

    m_list.InsertColumn(0, theApp.m_str_table.LoadText(L"TXT_ONLINE_COL_MATCH_SCORE").c_str(), LVCFMT_LEFT, theApp.DPI(62));
    m_list.InsertColumn(1, theApp.m_str_table.LoadText(L"TXT_TITLE").c_str(), LVCFMT_LEFT, theApp.DPI(220));
    m_list.InsertColumn(2, theApp.m_str_table.LoadText(L"TXT_ARTIST").c_str(), LVCFMT_LEFT, theApp.DPI(140));
    m_list.InsertColumn(3, theApp.m_str_table.LoadText(L"TXT_ALBUM").c_str(), LVCFMT_LEFT, theApp.DPI(140));
    m_list.InsertColumn(4, theApp.m_str_table.LoadText(L"TXT_LENGTH").c_str(), LVCFMT_LEFT, theApp.DPI(58));
    m_list.InsertColumn(5, theApp.m_str_table.LoadText(L"TXT_PATH").c_str(), LVCFMT_LEFT, theApp.DPI(180));

    // 底部按钮与统计区
    const int w_browse = theApp.DPI(132);
    const int w_ok = theApp.DPI(118);
    const int w_cancel = theApp.DPI(82);

    const int cancel_x = dlg_w - margin - w_cancel;
    const int ok_x = cancel_x - gap - w_ok;
    const int browse_x = ok_x - gap - w_browse;

    m_static_status.Create(L"", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
        CRect(margin, btn_y, browse_x - gap, btn_y + btn_h), this, IDC_ONLINE_BIND_STATUS);
    m_static_status.SetFont(&m_font);

    m_btn_browse_file.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_PICK_DISK_FILE").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(browse_x, btn_y, browse_x + w_browse, btn_y + btn_h), this, IDC_ONLINE_BIND_BROWSE_FILE);
    m_btn_browse_file.SetFont(&m_font);

    m_btn_ok.Create(theApp.m_str_table.LoadText(L"BTN_ONLINE_BIND_SELECTED").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        CRect(ok_x, btn_y, ok_x + w_ok, btn_y + btn_h), this, IDC_ONLINE_BIND_OK);
    m_btn_ok.SetFont(&m_font);

    m_btn_cancel.Create(theApp.m_str_table.LoadText(L"TXT_CANCEL").c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(cancel_x, btn_y, cancel_x + w_cancel, btn_y + btn_h), this, IDCANCEL);
    m_btn_cancel.SetFont(&m_font);

    {
        CWaitCursor wait_cursor;
        LoadMediaLibItems();
        ApplySearchFilter();
    }

    m_edit_search.SetFocus();
    return FALSE;
}

void COnlineBindMediaLibDlg::LoadMediaLibItems()
{
    m_all_items.clear();

    CSongDataManager::GetInstance().GetSongData([&](const CSongDataManager::SongDataMap& data_map) {
        m_all_items.reserve(data_map.size());
        for (const auto& kv : data_map)
        {
            const SongInfo& s = kv.second;
            if (s.file_path.empty()
                || COnlineTrackManager::IsOnlinePlaceholderUri(s.file_path)
                || CCommon::IsURL(s.file_path))
                continue;

            MediaLibRowItem row;
            row.song = s;
            std::wstring reason;
            row.match_score = COnlineTrackMatcher::ScorePair(m_online_song, s, reason);
            row.length_ms = s.length().toInt();
            row.file_name = CFilePathHelper(s.file_path).GetFileName();

            row.title_col = s.title.empty() ? row.file_name : s.title;
            if (s.is_cue && s.track > 0)
                row.title_col += L" [CUE #" + std::to_wstring(s.track) + L"]";
            row.artist_col = s.artist;
            row.album_col = s.album;
            row.length_col = s.length().isZero() ? L"-" : s.length().toString();

            m_all_items.push_back(std::move(row));
        }
    });

    // 默认顺序：按与当前占位曲目的匹配度降序排列，最接近的本地曲目直接排在顶部
    std::stable_sort(m_all_items.begin(), m_all_items.end(),
        [](const MediaLibRowItem& a, const MediaLibRowItem& b) {
            if (a.match_score != b.match_score)
                return a.match_score > b.match_score;
            return CCommon::StringCompareInLocalLanguage(a.title_col, b.title_col, true) < 0;
        });
}

void COnlineBindMediaLibDlg::ApplySearchFilter()
{
    CString search_cstr;
    m_edit_search.GetWindowTextW(search_cstr);
    std::wstring query = search_cstr.GetString();
    auto tokens = SplitWhitespaceTokens(query);

    m_filtered_indices.clear();
    m_filtered_indices.reserve(m_all_items.size());

    if (tokens.empty())
    {
        for (int i = 0; i < static_cast<int>(m_all_items.size()); ++i)
            m_filtered_indices.push_back(i);
    }
    else
    {
        for (int i = 0; i < static_cast<int>(m_all_items.size()); ++i)
        {
            const auto& item = m_all_items[i];
            bool all_matched = true;
            for (const auto& tok : tokens)
            {
                bool hit = theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(tok, item.title_col)
                    || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(tok, item.artist_col)
                    || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(tok, item.album_col)
                    || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(tok, item.file_name)
                    || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(tok, item.song.file_path);
                if (!hit)
                {
                    all_matched = false;
                    break;
                }
            }
            if (all_matched)
                m_filtered_indices.push_back(i);
        }
    }

    SortFilteredIndices();

    m_list.SetItemCountEx(static_cast<int>(m_filtered_indices.size()), LVSICF_NOINVALIDATEALL);
    if (!m_filtered_indices.empty())
    {
        m_list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(0, FALSE);
    }
    m_list.Invalidate();
    m_btn_ok.EnableWindow(!m_filtered_indices.empty() ? TRUE : FALSE);
    UpdateStatusText();
}

void COnlineBindMediaLibDlg::SortFilteredIndices()
{
    if (m_filtered_indices.size() < 2)
        return;

    if (m_sort_order == ColumnSortOrder::Default || m_sort_col < 0)
    {
        // m_all_items 始终保持默认排序（匹配度降序），按原下标排序即恢复默认顺序
        std::sort(m_filtered_indices.begin(), m_filtered_indices.end());
        return;
    }

    const int col = m_sort_col;
    const bool asc = (m_sort_order == ColumnSortOrder::Ascending);
    std::stable_sort(m_filtered_indices.begin(), m_filtered_indices.end(),
        [this, col, asc](int lhs_idx, int rhs_idx) {
            const auto& a = m_all_items[lhs_idx];
            const auto& b = m_all_items[rhs_idx];
            int cmp = 0;
            switch (col)
            {
            case 0: // 匹配度
                cmp = (a.match_score < b.match_score) ? -1 : ((a.match_score > b.match_score) ? 1 : 0);
                break;
            case 1: // 标题
                cmp = CCommon::StringCompareInLocalLanguage(a.title_col, b.title_col, true);
                break;
            case 2: // 艺术家
                cmp = CCommon::StringCompareInLocalLanguage(a.artist_col, b.artist_col, true);
                break;
            case 3: // 唱片集
                cmp = CCommon::StringCompareInLocalLanguage(a.album_col, b.album_col, true);
                break;
            case 4: // 时长
                cmp = (a.length_ms < b.length_ms) ? -1 : ((a.length_ms > b.length_ms) ? 1 : 0);
                break;
            case 5: // 路径
                cmp = CCommon::StringCompareInLocalLanguage(a.song.file_path, b.song.file_path, true);
                break;
            default:
                break;
            }
            if (cmp != 0)
                return asc ? (cmp < 0) : (cmp > 0);
            // 相同值时按默认顺序（匹配度降序）稳定排列
            return lhs_idx < rhs_idx;
        });
}

void COnlineBindMediaLibDlg::UpdateHeaderSortIndicator()
{
    CHeaderCtrl* pHeader = m_list.GetHeaderCtrl();
    if (pHeader == nullptr)
        return;

    int col_count = pHeader->GetItemCount();
    for (int c = 0; c < col_count; ++c)
    {
        HDITEMW hdi{};
        hdi.mask = HDI_FORMAT;
        if (pHeader->GetItem(c, &hdi))
        {
            hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (c == m_sort_col)
            {
                if (m_sort_order == ColumnSortOrder::Ascending)
                    hdi.fmt |= HDF_SORTUP;
                else if (m_sort_order == ColumnSortOrder::Descending)
                    hdi.fmt |= HDF_SORTDOWN;
            }
            pHeader->SetItem(c, &hdi);
        }
    }
}

void COnlineBindMediaLibDlg::UpdateStatusText()
{
    std::wstring txt = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_MEDIALIB_COUNT",
        { m_filtered_indices.size(), m_all_items.size() });
    m_static_status.SetWindowTextW(txt.c_str());
}

bool COnlineBindMediaLibDlg::ConfirmSelectedRow()
{
    int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (sel < 0 || sel >= static_cast<int>(m_filtered_indices.size()))
        return false;

    const auto& item = m_all_items[m_filtered_indices[sel]];
    if (!CCommon::FileExist(item.song.file_path))
    {
        MessageBoxW(theApp.m_str_table.LoadText(L"MSG_ONLINE_LOCAL_FILE_NOT_EXIST").c_str(),
            nullptr, MB_ICONWARNING | MB_OK);
        return false;
    }

    m_selected_local_path = item.song.file_path;
    m_selected_cue_track = item.song.is_cue ? item.song.track : 0;
    m_selected_display_name = item.title_col;
    EndDialog(IDOK);
    return true;
}

void COnlineBindMediaLibDlg::OnOK()
{
    ConfirmSelectedRow();
}

void COnlineBindMediaLibDlg::OnSearchChanged()
{
    ApplySearchFilter();
}

void COnlineBindMediaLibDlg::OnBtnClearSearch()
{
    m_edit_search.SetWindowTextW(L"");
    m_edit_search.SetFocus();
}

void COnlineBindMediaLibDlg::OnBtnBrowseFile()
{
    std::wstring filter = FilterHelper::GetAudioFileFilter();
    CFileDialog dlg(TRUE, nullptr, nullptr, OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST, filter.c_str(), this);
    if (dlg.DoModal() != IDOK)
        return;

    std::wstring picked = dlg.GetPathName().GetString();
    if (picked.empty() || !CCommon::FileExist(picked))
        return;

    m_selected_local_path = picked;
    m_selected_cue_track = 0;
    m_selected_display_name = CFilePathHelper(picked).GetFileName();
    EndDialog(IDOK);
}

void COnlineBindMediaLibDlg::OnBtnBindSelected()
{
    ConfirmSelectedRow();
}

void COnlineBindMediaLibDlg::OnDblClkList(NMHDR* pNMHDR, LRESULT* pResult)
{
    ConfirmSelectedRow();
    *pResult = 0;
}

void COnlineBindMediaLibDlg::OnColumnClick(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    if (pNMLV != nullptr)
    {
        int col = pNMLV->iSubItem;
        // 记住当前选中的底层条目，排序后保持选中状态
        int old_sel = m_list.GetNextItem(-1, LVNI_SELECTED);
        int selected_all_idx = (old_sel >= 0 && old_sel < static_cast<int>(m_filtered_indices.size()))
            ? m_filtered_indices[old_sel] : -1;

        if (col != m_sort_col)
        {
            m_sort_col = col;
            m_sort_order = ColumnSortOrder::Ascending;
        }
        else if (m_sort_order == ColumnSortOrder::Default)
        {
            m_sort_order = ColumnSortOrder::Ascending;
        }
        else if (m_sort_order == ColumnSortOrder::Ascending)
        {
            m_sort_order = ColumnSortOrder::Descending;
        }
        else
        {
            m_sort_order = ColumnSortOrder::Default;
            m_sort_col = -1;
        }

        SortFilteredIndices();
        UpdateHeaderSortIndicator();

        if (old_sel >= 0)
            m_list.SetItemState(old_sel, 0, LVIS_SELECTED | LVIS_FOCUSED);

        int new_sel = -1;
        if (selected_all_idx >= 0)
        {
            for (int i = 0; i < static_cast<int>(m_filtered_indices.size()); ++i)
            {
                if (m_filtered_indices[i] == selected_all_idx)
                {
                    new_sel = i;
                    break;
                }
            }
        }
        if (new_sel < 0 && !m_filtered_indices.empty())
            new_sel = 0;

        if (new_sel >= 0)
        {
            m_list.SetItemState(new_sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            m_list.EnsureVisible(new_sel, FALSE);
        }
        m_list.Invalidate();
    }
    *pResult = 0;
}

void COnlineBindMediaLibDlg::OnGetDispInfo(NMHDR* pNMHDR, LRESULT* pResult)
{
    NMLVDISPINFO* pDispInfo = reinterpret_cast<NMLVDISPINFO*>(pNMHDR);
    LVITEMW* pItem = &pDispInfo->item;
    if ((pItem->mask & LVIF_TEXT) && pItem->iItem >= 0 && pItem->iItem < static_cast<int>(m_filtered_indices.size()))
    {
        const auto& item = m_all_items[m_filtered_indices[pItem->iItem]];
        std::wstring text;
        switch (pItem->iSubItem)
        {
        case 0:
            text = (item.match_score >= 40) ? (std::to_wstring(item.match_score) + L"%") : L"-";
            break;
        case 1:
            text = item.title_col;
            break;
        case 2:
            text = item.artist_col;
            break;
        case 3:
            text = item.album_col;
            break;
        case 4:
            text = item.length_col;
            break;
        case 5:
            text = item.song.file_path;
            break;
        default:
            break;
        }
        wcsncpy_s(pItem->pszText, pItem->cchTextMax, text.c_str(), _TRUNCATE);
    }
    *pResult = 0;
}
