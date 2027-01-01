#pragma once
#include "OnlineTrackMatcher.h"
#include <vector>

class COnlineMatchPreviewDlg : public CDialog
{
public:
    explicit COnlineMatchPreviewDlg(std::vector<OnlineTrackMatchEntry> entries, CWnd* pParent = nullptr);
    virtual ~COnlineMatchPreviewDlg();

    int GetAppliedCount() const { return m_applied_count; }

protected:
    enum ControlId
    {
        IDC_STATIC_SUMMARY = 2201,
        IDC_LIST_MATCHES = 2202,
        IDC_BTN_NEXT_CANDIDATE = 2203,
        IDC_BTN_BROWSE_LOCAL = 2204,
        IDC_BTN_CHECK_HIGH = 2205,
        IDC_BTN_APPLY = 2206,
        IDC_STATIC_THRESHOLD = 2207,
        IDC_EDIT_THRESHOLD = 2208,
        IDC_STATIC_PERCENT = 2209,
        IDC_BTN_CHECK_THRESHOLD = 2210
    };

    virtual BOOL OnInitDialog() override;
    virtual BOOL PreTranslateMessage(MSG* pMsg) override;
    virtual void OnOK() override {}
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* lpMMI);
    afx_msg void OnBtnNextCandidate();
    afx_msg void OnBtnBrowseLocal();
    afx_msg void OnBtnCheckHigh();
    afx_msg void OnBtnCheckByThreshold();
    afx_msg void OnBtnApply();
    afx_msg void OnDblClkList(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnItemChangedList(NMHDR* pNMHDR, LRESULT* pResult);

    DECLARE_MESSAGE_MAP()

private:
    void LayoutControls(int cx, int cy);
    void RefreshRow(int row);
    void UpdateSummaryText();
    int GetSelectedRow() const;

    std::vector<OnlineTrackMatchEntry> m_entries;
    int m_applied_count{};
    bool m_populating{ false };

    std::vector<BYTE> m_dlg_template;
    CFont m_font;
    CStatic m_summary;
    CListCtrl m_list;
    CButton m_btn_next_cand;
    CButton m_btn_browse;
    CButton m_btn_check_high;
    CStatic m_static_threshold;
    CEdit m_edit_threshold;
    CStatic m_static_percent;
    CButton m_btn_check_threshold;
    CButton m_btn_apply;
    CButton m_btn_cancel;
};
