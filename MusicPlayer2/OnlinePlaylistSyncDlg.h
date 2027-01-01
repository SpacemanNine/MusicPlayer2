#pragma once
#include "OnlinePlaylistSync.h"
#include <atomic>
#include <vector>

class COnlinePlaylistSyncDlg : public CDialog
{
public:
    explicit COnlinePlaylistSyncDlg(CWnd* pParent = nullptr);
    virtual ~COnlinePlaylistSyncDlg();

    const std::vector<std::wstring>& GetSyncedPlaylistPaths() const { return m_synced_paths; }
    bool ShouldRunAutoMatch() const { return m_request_auto_match; }

protected:
    enum ControlId
    {
        IDC_STATIC_CLI_LABEL = 2101,
        IDC_EDIT_CLI_PATH = 2102,
        IDC_BTN_FETCH = 2103,
        IDC_BTN_IMPORT_JSON = 2104,
        IDC_LIST_PLAYLISTS = 2105,
        IDC_STATIC_STATUS = 2106,
        IDC_BTN_SYNC_SELECTED = 2107
    };

    enum CustomMsg
    {
        WM_SYNC_PROGRESS = WM_APP + 201,
        WM_FETCH_DONE = WM_APP + 202,
        WM_SYNC_DONE = WM_APP + 203
    };

    struct FetchResultPayload
    {
        bool ok{ false };
        std::vector<OnlinePlaylistInfo> playlists;
        std::wstring err_msg;
    };

    struct SyncResultPayload
    {
        bool ok{ false };
        int synced_playlist_count{};
        int total_added{};
        int total_updated{};
        int total_removed{};
        int total_preserved_local{};
        int total_unbound{};
        std::vector<std::wstring> synced_paths;
        std::wstring err_msg;
    };

    virtual BOOL OnInitDialog() override;
    virtual void OnCancel() override;
    afx_msg void OnBtnFetch();
    afx_msg void OnBtnImportJson();
    afx_msg void OnBtnSyncSelected();
    afx_msg LRESULT OnSyncProgress(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnFetchDone(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnSyncDone(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    void SetBusyState(bool busy);
    void PopulatePlaylistList();

    std::vector<BYTE> m_dlg_template;
    CFont m_font;
    CStatic m_label_cli;
    CEdit m_edit_cli;
    CButton m_btn_fetch;
    CButton m_btn_import_json;
    CListCtrl m_list;
    CStatic m_status;
    CButton m_btn_sync;
    CButton m_btn_close;

    std::vector<OnlinePlaylistInfo> m_remote_playlists;
    std::vector<std::wstring> m_synced_paths;
    std::atomic<bool> m_busy{ false };
    bool m_request_auto_match{ false };
};
