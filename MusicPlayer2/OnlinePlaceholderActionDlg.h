#pragma once
#include "SongInfo.h"
#include <vector>

class COnlinePlaceholderActionDlg : public CDialog
{
public:
    enum ActionResult
    {
        ACT_CANCEL = 0,
        ACT_BIND_LOCAL,
        ACT_OPEN_WEB,
        ACT_OPEN_CLIENT
    };

    explicit COnlinePlaceholderActionDlg(const SongInfo& song, CWnd* pParent = nullptr);
    virtual ~COnlinePlaceholderActionDlg();

    ActionResult GetActionResult() const { return m_action_result; }

protected:
    enum ControlId
    {
        IDC_ONLINE_ACT_INFO = 2001,
        IDC_ONLINE_ACT_BIND_LOCAL = 2002,
        IDC_ONLINE_ACT_OPEN_WEB = 2003,
        IDC_ONLINE_ACT_OPEN_CLIENT = 2004
    };

    virtual BOOL OnInitDialog() override;
    afx_msg void OnBtnBindLocal();
    afx_msg void OnBtnOpenWeb();
    afx_msg void OnBtnOpenClient();

    DECLARE_MESSAGE_MAP()

private:
    SongInfo m_song;
    ActionResult m_action_result{ ACT_CANCEL };
    std::vector<BYTE> m_dlg_template;
    CFont m_font;
    CStatic m_info_static;
    CButton m_btn_bind;
    CButton m_btn_web;
    CButton m_btn_client;
    CButton m_btn_cancel;
};
