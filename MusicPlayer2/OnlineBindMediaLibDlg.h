#pragma once
#include "SongInfo.h"
#include <string>
#include <vector>

class COnlineBindMediaLibDlg : public CDialog
{
public:
    explicit COnlineBindMediaLibDlg(const SongInfo& online_song, CWnd* pParent = nullptr);
    virtual ~COnlineBindMediaLibDlg();

    const std::wstring& GetSelectedLocalPath() const { return m_selected_local_path; }
    int GetSelectedCueTrack() const { return m_selected_cue_track; }
    const std::wstring& GetSelectedDisplayName() const { return m_selected_display_name; }

protected:
    enum ControlId
    {
        IDC_ONLINE_BIND_TARGET = 2301,
        IDC_ONLINE_BIND_SEARCH = 2302,
        IDC_ONLINE_BIND_CLEAR = 2303,
        IDC_ONLINE_BIND_LIST = 2304,
        IDC_ONLINE_BIND_STATUS = 2305,
        IDC_ONLINE_BIND_BROWSE_FILE = 2306,
        IDC_ONLINE_BIND_OK = 2307
    };

    enum class ColumnSortOrder
    {
        Default = 0,
        Ascending,
        Descending
    };

    struct MediaLibRowItem
    {
        SongInfo song;
        int match_score{};
        int length_ms{};
        std::wstring title_col;
        std::wstring artist_col;
        std::wstring album_col;
        std::wstring length_col;
        std::wstring file_name;
    };

    virtual BOOL OnInitDialog() override;
    virtual void OnOK() override;
    afx_msg void OnSearchChanged();
    afx_msg void OnBtnClearSearch();
    afx_msg void OnBtnBrowseFile();
    afx_msg void OnBtnBindSelected();
    afx_msg void OnDblClkList(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnGetDispInfo(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnColumnClick(NMHDR* pNMHDR, LRESULT* pResult);

    DECLARE_MESSAGE_MAP()

private:
    void LoadMediaLibItems();
    void ApplySearchFilter();
    void SortFilteredIndices();
    void UpdateHeaderSortIndicator();
    void UpdateStatusText();
    bool ConfirmSelectedRow();

    SongInfo m_online_song;
    std::vector<MediaLibRowItem> m_all_items;
    std::vector<int> m_filtered_indices;
    int m_sort_col{ -1 };
    ColumnSortOrder m_sort_order{ ColumnSortOrder::Default };

    std::wstring m_selected_local_path;
    int m_selected_cue_track{};
    std::wstring m_selected_display_name;

    std::vector<BYTE> m_dlg_template;
    CFont m_font;
    CStatic m_static_target;
    CEdit m_edit_search;
    CButton m_btn_clear;
    CListCtrl m_list;
    CStatic m_static_status;
    CButton m_btn_browse_file;
    CButton m_btn_ok;
    CButton m_btn_cancel;
};
