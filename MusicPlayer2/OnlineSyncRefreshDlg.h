#pragma once
#include "OnlinePlaylistSync.h"
#include <atomic>
#include <string>
#include <thread>
#include <vector>

class COnlineSyncRefreshDlg : public CDialog
{
public:
    explicit COnlineSyncRefreshDlg(const std::wstring& local_playlist_path, CWnd* pParent = nullptr);
    virtual ~COnlineSyncRefreshDlg();

    bool IsSucceeded() const { return m_succeeded; }
    bool ShouldRunAutoMatch() const { return m_request_auto_match; }
    const OnlineSyncMergeStats& GetMergeStats() const { return m_stats; }

protected:
    enum ControlId
    {
        IDC_ONLINE_REF_HEADER = 2401,
        IDC_ONLINE_REF_STAGE = 2402,
        IDC_ONLINE_REF_PERCENT = 2403,
        IDC_ONLINE_REF_PROGRESS = 2404,
        IDC_ONLINE_REF_LOG = 2405,
        IDC_ONLINE_REF_AUTO_MATCH = 2406,
        IDC_ONLINE_REF_RETRY = 2407,
        IDC_ONLINE_REF_CLOSE = 2408
    };

    enum CustomMsg
    {
        WM_REFRESH_PROGRESS = WM_APP + 221,
        WM_REFRESH_DONE = WM_APP + 222
    };

    struct RefreshResultPayload
    {
        bool ok{ false };
        bool canceled{ false };
        OnlineSyncMergeStats stats;
        std::wstring err_msg;
    };

    virtual BOOL OnInitDialog() override;
    virtual void OnCancel() override;
    afx_msg void OnDestroy();
    afx_msg void OnBtnAutoMatch();
    afx_msg void OnBtnRetry();
    afx_msg void OnBtnClose();
    afx_msg LRESULT OnRefreshProgress(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnRefreshDone(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    void StartRefreshWorker();
    void AppendLogLine(const std::wstring& line);
    void JoinWorkerIfNeeded();

    std::wstring m_local_playlist_path;
    SyncedPlaylistConfig m_cfg;
    bool m_has_cfg{ false };

    std::vector<BYTE> m_dlg_template;
    CFont m_font;
    CStatic m_static_header;
    CStatic m_static_stage;
    CStatic m_static_percent;
    CProgressCtrl m_progress;
    CEdit m_edit_log;
    CButton m_btn_auto_match;
    CButton m_btn_retry;
    CButton m_btn_close;

    std::thread m_worker;
    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_cancel_requested{ false };
    bool m_succeeded{ false };
    bool m_request_auto_match{ false };
    OnlineSyncMergeStats m_stats;
};
