// ListCtrlEx.cpp : 实现文件
//

#include "stdafx.h"
#include "MusicPlayer2.h"
#include "Player.h"
#include "PlayListCtrl.h"
#include "SongInfoHelper.h"
#include "OnlineTrackManager.h"

// CPlayListCtrl

IMPLEMENT_DYNAMIC(CPlayListCtrl, CListCtrlEx)

//通过构造函数参数传递列表中所有文件的信息的引用
CPlayListCtrl::CPlayListCtrl(const vector<SongInfo>& all_song_info) :m_all_song_info{ all_song_info }
{
    m_toolTip.CreateEx(this, TTS_ALWAYSTIP | TTS_NOPREFIX, WS_EX_TRANSPARENT);
}

CPlayListCtrl::~CPlayListCtrl()
{
}

bool CPlayListCtrl::IsFiltered() const
{
    return m_searched || m_online_filtered;
}

void CPlayListCtrl::ShowPlaylist(DisplayFormat display_format, bool search_result)
{
    m_searched = search_result;
    m_online_filtered = (COnlineTrackManager::GetInstance().GetFilterMode() != OnlinePlaylistFilterMode::ALL);
    m_filtered_indices.clear();
    m_list_data.clear();
    if (m_all_song_info.size() == 1 && m_all_song_info[0].file_path.empty())
    {
        DeleteAllItems();
        return;
    }

    if (!search_result && !m_online_filtered)		//显示所有曲目
    {
        int index{};
        for (const auto& song : m_all_song_info)
        {
            CListCtrlEx::RowData row_data;
            row_data[0] = std::to_wstring(index + 1);
            row_data[1] = CSongInfoHelper::GetDisplayStr(song, display_format);
            row_data[2] = song.length().toString();
            m_list_data.push_back(std::move(row_data));
            index++;
        }
    }
    else		//显示搜索/筛选后的曲目
    {
        if (search_result)
        {
            for (int index : m_search_result)
            {
                if (index >= 0 && index < static_cast<int>(m_all_song_info.size())
                    && COnlineTrackManager::GetInstance().MatchesFilter(m_all_song_info[index]))
                {
                    m_filtered_indices.push_back(index);
                }
            }
        }
        else
        {
            for (int index = 0; index < static_cast<int>(m_all_song_info.size()); ++index)
            {
                if (COnlineTrackManager::GetInstance().MatchesFilter(m_all_song_info[index]))
                {
                    m_filtered_indices.push_back(index);
                }
            }
        }

        if (m_filtered_indices.empty())
        {
            CListCtrlEx::RowData row_data;
            row_data[0] = wstring();
            row_data[1] = theApp.m_str_table.LoadText(L"TXT_PLAYLIST_CTRL_NO_RESULT_TO_SHOW");
            m_list_data.push_back(std::move(row_data));
        }
        else
        {
            for (int index : m_filtered_indices)
            {
                CListCtrlEx::RowData row_data;
                row_data[0] = std::to_wstring(index + 1);
                row_data[1] = CSongInfoHelper::GetDisplayStr(m_all_song_info[index], display_format);
                row_data[2] = m_all_song_info[index].length().toString();
                m_list_data.push_back(std::move(row_data));
            }
        }
    }
    SetListData(&m_list_data);
}

void CPlayListCtrl::QuickSearch(const wstring & key_word)
{
    m_search_result.clear();
    if (key_word.empty())
        return;
    for (size_t i{}; i < m_all_song_info.size(); i++)
    {
        if (theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(key_word, m_all_song_info[i].GetFileName())
            || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(key_word, m_all_song_info[i].title)
            || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(key_word, m_all_song_info[i].artist)
            || theApp.m_chinese_pingyin_res.IsStringMatchWithPingyin(key_word, m_all_song_info[i].album))
            m_search_result.push_back(i);
    }
}

void CPlayListCtrl::GetItemSelectedSearched(vector<int>& item_selected)
{
    item_selected.clear();
    POSITION pos = GetFirstSelectedItemPosition();
    if (pos != NULL)
    {
        while (pos)
        {
            int nItem = GetNextSelectedItem(pos);
            CString str;
            str = GetItemText(nItem, 0);
            item_selected.push_back(_ttoi(str) - 1);
        }
    }
}

void CPlayListCtrl::ShowPopupMenu(CMenu* pMenu, int item_index, CWnd* pWnd)
{
    m_toolTip.Pop();
    CListCtrlEx::ShowPopupMenu(pMenu, item_index, pWnd);
}

void CPlayListCtrl::AdjustColumnWidth()
{
    vector<int> width;
    CalculateColumeWidth(width);

    for (size_t i{}; i<width.size(); i++)
        SetColumnWidth(i, width[i]);
}


bool CPlayListCtrl::SetRowHeight(int height)
{
    //调用基类CListCtrlEx::SetRowHeight函数，指定了列表左侧的空白宽度
    return CListCtrlEx::SetRowHeight(height, theApp.DPI(6) - 4);
}

BEGIN_MESSAGE_MAP(CPlayListCtrl, CListCtrlEx)
    ON_NOTIFY_REFLECT(NM_CUSTOMDRAW, CPlayListCtrl::OnNMCustomdraw)
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONDOWN()
    ON_WM_RBUTTONDOWN()
    ON_NOTIFY_REFLECT(NM_CUSTOMDRAW, &CListCtrlEx::OnNMCustomdraw)
END_MESSAGE_MAP()


// CPlayListCtrl 消息处理程序

void CPlayListCtrl::CalculateColumeWidth(vector<int>& width)
{
    width.resize(3);

    width[0] = theApp.DPI(40);
    width[2] = theApp.DPI(50);
    CRect rect;
    GetWindowRect(rect);
    width[1] = rect.Width() - width[0] - width[2] - theApp.DPI(20) - 1;
}

void CPlayListCtrl::OnMouseMove(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    //如果开启文本提示
    if (theApp.m_media_lib_setting_data.show_playlist_tooltip)
    {
        LVHITTESTINFO lvhti;

        // 判断鼠标当前所在的位置(行, 列)
        lvhti.pt = point;
        SubItemHitTest(&lvhti);

        //如果鼠标移动到另一行, 则进行处理; 否则, 不做处理
        if (lvhti.iItem != m_nItem)
        {
            // 保存当前鼠标所在的行
            m_nItem = lvhti.iItem;

            // 如果鼠标移动到一个合法的行，则显示新的提示信息，否则不显示提示
            if (m_nItem >= 0 && m_nItem < static_cast<int>(m_all_song_info.size()) && !m_dragging)
            {
                int song_index;
                if (!IsFiltered())
                {
                    song_index = m_nItem;
                }
                else
                {
                    CString str = GetItemText(m_nItem, 0);
                    song_index = _ttoi(str) - 1;
                }
                if (song_index < 0 || song_index >= static_cast<int>(m_all_song_info.size()))
                    return;

                CString dis_str = GetItemText(m_nItem, 1);
                int strWidth = GetStringWidth(dis_str) + theApp.DPI(10);		//获取要显示当前字符串的最小宽度
                int columnWidth = GetColumnWidth(1);	//获取鼠标指向列的宽度
                bool show_title = (columnWidth < strWidth);		//当单元格内的的字符无法显示完全时在提示的第1行显示单元格内文本
                bool show_full_path = (!CPlayer::GetInstance().IsFolderMode() || CPlayer::GetInstance().IsContainSubFolder());
                CString str_tip = CSongInfoHelper::GetPlaylistItemToolTip(m_all_song_info[song_index], show_title, show_full_path).c_str();

                m_toolTip.SetMaxTipWidth(theApp.DPI(400));		//设置提示信息的宽度，以支持提示换行

                m_toolTip.AddTool(this, str_tip);
                m_toolTip.Pop();			// 显示提示框
            }
            else
            {
                m_toolTip.AddTool(this, _T(""));
                m_toolTip.Pop();
            }
        }
    }
    else
    {
        m_toolTip.AddTool(this, _T(""));
        m_toolTip.Pop();
    }
    CListCtrlEx::OnMouseMove(nFlags, point);
}


BOOL CPlayListCtrl::PreTranslateMessage(MSG* pMsg)
{
    // TODO: 在此添加专用代码和/或调用基类
    if (m_toolTip.GetSafeHwnd() && pMsg->message == WM_MOUSEMOVE)
    {
        m_toolTip.RelayEvent(pMsg);
    }

    return CListCtrlEx::PreTranslateMessage(pMsg);
}


void CPlayListCtrl::PreSubclassWindow()
{
    // TODO: 在此添加专用代码和/或调用基类
    //CWindowDC dc(this);
    //HDC hDC = dc.GetSafeHdc();
    //m_dpi = GetDeviceCaps(hDC, LOGPIXELSY);

    CListCtrlEx::PreSubclassWindow();

    //将提示信息设为置顶
    m_toolTip.SetWindowPos(&CWnd::wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    //初始化播放列表
    DWORD style = GetExtendedStyle();
    style = (style | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    style &= ~LVS_EX_LABELTIP;      //播放列表控件使用自己的鼠标提示，因此不需要LVS_EX_LABELTIP样式
    SetExtendedStyle(style);
    vector<int> width;
    CalculateColumeWidth(width);
    InsertColumn(0, theApp.m_str_table.LoadText(L"TXT_SERIAL_NUMBER").c_str(), LVCFMT_LEFT, width[0]);
    InsertColumn(1, theApp.m_str_table.LoadText(L"TXT_TRACK").c_str(), LVCFMT_LEFT, width[1]);
    InsertColumn(2, theApp.m_str_table.LoadText(L"TXT_LENGTH").c_str(), LVCFMT_LEFT, width[2]);
    SetCtrlAEnable(true);

    SetRowHeight(theApp.DPI(theApp.m_media_lib_setting_data.playlist_item_height));

}


void CPlayListCtrl::OnNMCustomdraw(NMHDR *pNMHDR, LRESULT *pResult)
{
    *pResult = CDRF_DODEFAULT;
    LPNMLVCUSTOMDRAW lplvdr = reinterpret_cast<LPNMLVCUSTOMDRAW>(pNMHDR);
    NMCUSTOMDRAW& nmcd = lplvdr->nmcd;
    static bool this_item_select = false;
    static bool this_item_is_online = false;
    static bool this_item_dark_bg = false;
    static COLORREF this_item_bk = 0;
    switch (lplvdr->nmcd.dwDrawStage)	//判断状态
    {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT:			//如果为画ITEM之前就要进行颜色的改变
        this_item_is_online = false;
        this_item_dark_bg = false;
        if (IsWindowEnabled())
        {
            this_item_select = false;
            int highlight_item{ m_highlight_item };
            bool is_filtered = IsFiltered();
            if (is_filtered && m_filtered_indices.empty())		//如果播放列表处于搜索或筛选状态且没有结果
            {
                if (GetItemState(nmcd.dwItemSpec, LVIS_SELECTED) == LVIS_SELECTED)	//不允许选中行
                    SetItemState(nmcd.dwItemSpec, 0, LVIS_SELECTED);
                lplvdr->clrText = GRAY(140);
                lplvdr->clrTextBk = GRAY(255);
            }
            else
            {
                if (!is_filtered)	//当播放列表不处于搜索/筛选状态时
                {
                    highlight_item = m_highlight_item;
                }
                else		//如果播放列表处于搜索或筛选状态，则高亮项目应该为筛选结果的索引
                {
                    auto iter = std::find(m_filtered_indices.begin(), m_filtered_indices.end(), m_highlight_item);
                    if (iter == m_filtered_indices.end())
                        highlight_item = -1;
                    else
                        highlight_item = static_cast<int>(iter - m_filtered_indices.begin());
                }
                //当选中行又是高亮行时设置颜色
                if (GetItemState(nmcd.dwItemSpec, LVIS_SELECTED) == LVIS_SELECTED && nmcd.dwItemSpec == highlight_item)
                {
                    this_item_select = true;
                    this_item_dark_bg = true;
                    //SetItemState(nmcd.dwItemSpec, 0, LVIS_SELECTED);
                    lplvdr->clrText = m_theme_color.light3;
                    lplvdr->clrTextBk = m_theme_color.dark1;
                }
                //设置选中行的颜色
                else if (GetItemState(nmcd.dwItemSpec, LVIS_SELECTED) == LVIS_SELECTED)
                {
                    this_item_select = true;
                    //SetItemState(nmcd.dwItemSpec, 0, LVIS_SELECTED);
                    lplvdr->clrText = m_theme_color.dark3;
                    lplvdr->clrTextBk = m_theme_color.light2;
                }
                //设置高亮行的颜色
                else if (nmcd.dwItemSpec == highlight_item)
                {
                    lplvdr->clrText = m_theme_color.dark2;
                    //lplvdr->clrText = 0;
                    lplvdr->clrTextBk = m_theme_color.light3;
                }
                //设置偶数行的颜色
                else if (nmcd.dwItemSpec % 2 == 0)
                {
                    lplvdr->clrText = CColorConvert::m_gray_color.dark3;
                    lplvdr->clrTextBk = CColorConvert::m_gray_color.light3;
                }
                //设置奇数行的颜色
                else
                {
                    lplvdr->clrText = CColorConvert::m_gray_color.dark3;
                    lplvdr->clrTextBk = CColorConvert::m_gray_color.light4;
                }

                // 在线云端曲目：记录图标状态；未绑定本地文件的占位曲目置灰显示
                int actual_index = -1;
                if (!is_filtered)
                    actual_index = static_cast<int>(nmcd.dwItemSpec);
                else if (nmcd.dwItemSpec < m_filtered_indices.size())
                    actual_index = m_filtered_indices[nmcd.dwItemSpec];
                if (actual_index >= 0 && actual_index < static_cast<int>(m_all_song_info.size()))
                {
                    const wstring& fp = m_all_song_info[actual_index].file_path;
                    if (COnlineTrackManager::IsOnlinePlaceholderUri(fp))
                    {
                        this_item_is_online = true;
                        if (COnlineTrackManager::GetInstance().IsUnboundPlaceholder(fp))
                            lplvdr->clrText = GRAY(145);
                    }
                }
            }

            this_item_bk = lplvdr->clrTextBk;

            //用背景色填充单元格，以去掉每行前面的空白
            CRect rect = nmcd.rc;
            CDC* pDC = CDC::FromHandle(nmcd.hdc);		//获取绘图DC
            COLORREF left_color{};
            left_color = lplvdr->clrTextBk;
            pDC->FillSolidRect(rect, left_color);
            //如果是高亮（正在播放）行，则在左侧绘制一个表示高亮的矩形
            bool is_search_result_empty = (is_filtered && m_filtered_indices.empty());
            if (nmcd.dwItemSpec == highlight_item && !is_search_result_empty)
            {
                CRect highlight_rect = rect;
                highlight_rect.right = highlight_rect.left + theApp.DPI(4);
                int hight = rect.Height() * 7 / 10;
                highlight_rect.top += (rect.Height() - hight) / 2;
                highlight_rect.bottom = highlight_rect.top + hight;
                pDC->FillSolidRect(highlight_rect, m_theme_color.dark1);
            }
        }
        else		//当控件被禁用时，显示文本设为灰色
        {
            lplvdr->clrText = GRAY(140);
            lplvdr->clrTextBk = GRAY(240);
            this_item_bk = lplvdr->clrTextBk;
        }
        *pResult = CDRF_NOTIFYPOSTPAINT;
        break;
    case CDDS_ITEMPOSTPAINT:
        if (this_item_is_online)
        {
            CRect rc_sub;
            if (GetSubItemRect(static_cast<int>(nmcd.dwItemSpec), 1, LVIR_BOUNDS, rc_sub))
            {
                const int icon_size = theApp.DPI(16);
                const int pad_right = theApp.DPI(4);
                if (rc_sub.Width() > icon_size + theApp.DPI(24))
                {
                    CRect rc_bg = rc_sub;
                    rc_bg.left = rc_sub.right - icon_size - pad_right * 2;
                    CDC* pDC = CDC::FromHandle(nmcd.hdc);
                    pDC->FillSolidRect(rc_bg, this_item_bk);

                    int icon_x = rc_sub.right - icon_size - pad_right;
                    int icon_y = rc_sub.top + (rc_sub.Height() - icon_size) / 2;
                    HICON hIcon = theApp.m_icon_mgr.GetHICON(
                        IconMgr::IT_Online,
                        this_item_dark_bg ? IconMgr::IS_OutlinedLight : IconMgr::IS_OutlinedDark,
                        IconMgr::IconSize::IS_DPI_16);
                    if (hIcon != nullptr)
                        ::DrawIconEx(nmcd.hdc, icon_x, icon_y, hIcon, icon_size, icon_size, 0, nullptr, DI_NORMAL);
                }
            }
        }
        if (this_item_select)
            SetItemState(nmcd.dwItemSpec, 0xFF, LVIS_SELECTED);
        //*pResult = CDRF_DODEFAULT;
        break;
    }
}
