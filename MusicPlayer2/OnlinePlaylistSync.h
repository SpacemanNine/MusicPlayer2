#pragma once
#include "OnlineTrackManager.h"
#include "SongInfo.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <shared_mutex>
#include <string>
#include <vector>

struct OnlinePlaylistInfo
{
    std::wstring platform{ L"netease" };
    std::wstring provider{ L"ncm-cli" };
    std::wstring encrypted_id;
    std::wstring original_id;
    std::wstring name;
    std::wstring cover_url;
    std::wstring jump_url;
    int track_count{};
    int special_type{};      // 5 = 红心歌单
    bool subscribed{ false };
};

struct SyncedPlaylistConfig
{
    std::wstring local_playlist_path;   // 绝对路径或相对于 playlist 目录的文件名
    std::wstring provider{ L"ncm-cli" };
    std::wstring platform{ L"netease" };
    std::wstring encrypted_id;
    std::wstring original_id;
    std::wstring name;
    std::wstring source_path;           // json provider 源文件路径
    int special_type{};
    int last_track_count{};             // 上次同步时的云端曲目数（用于刷新进度预估）
    std::int64_t last_sync_time{};
};

struct OnlineSyncMergeStats
{
    int added_count{};
    int updated_count{};
    int removed_placeholder_count{};
    int preserved_local_count{};
    int already_bound_count{};
    int total_remote_count{};
};

struct OnlineSyncProgressEvent
{
    int percent{ -1 };          // 0..100 表示确定进度，-1 表示保持/不确定
    std::wstring stage_text;    // 当前正在做什么（显示在进度条上方状态行）
    std::wstring log_line;      // 可选：追加到过程日志的一行详情
};

using OnlineSyncProgressCallback = std::function<void(const std::wstring& status_text)>;
using OnlineSyncDetailedCallback = std::function<void(const OnlineSyncProgressEvent& ev)>;

class IOnlineSyncProvider
{
public:
    virtual ~IOnlineSyncProvider() = default;
    virtual std::wstring GetProviderName() const = 0;
    virtual bool FetchPlaylists(std::vector<OnlinePlaylistInfo>& out_list, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr) = 0;
    virtual bool FetchPlaylistTracks(const OnlinePlaylistInfo& playlist, std::vector<OnlineTrackMeta>& out_tracks, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr) = 0;
};

class CNcmCliSyncProvider : public IOnlineSyncProvider
{
public:
    explicit CNcmCliSyncProvider(std::wstring cli_path = L"ncm-cli");

    std::wstring GetProviderName() const override { return L"ncm-cli"; }
    bool FetchPlaylists(std::vector<OnlinePlaylistInfo>& out_list, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr) override;
    bool FetchPlaylistTracks(const OnlinePlaylistInfo& playlist, std::vector<OnlineTrackMeta>& out_tracks, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr) override;
    bool FetchPlaylistTracksDetailed(const OnlinePlaylistInfo& playlist, std::vector<OnlineTrackMeta>& out_tracks, std::wstring& err_msg, OnlineSyncDetailedCallback detail_cb = nullptr, const std::atomic<bool>* cancel_flag = nullptr);

    // 静态纯解析方法（便于单元测试与外部复用）
    static bool ParseNcmPlaylistListJson(const std::string& json_utf8, bool is_collected, std::vector<OnlinePlaylistInfo>& out_list, int& out_record_count, std::wstring& err_msg);
    static bool ParseNcmPlaylistTracksJson(const std::string& json_utf8, std::vector<OnlineTrackMeta>& out_tracks, std::wstring& err_msg);
    static bool RunCommandCaptureUtf8(const std::wstring& cli_path, const std::wstring& args, std::string& stdout_utf8, std::string& stderr_utf8, DWORD& exit_code, std::wstring& err_msg);

private:
    bool FetchPlaylistsBySubcmd(const std::wstring& subcmd, bool is_collected, std::vector<OnlinePlaylistInfo>& out_list, std::wstring& err_msg);
    std::wstring m_cli_path;
};

class COnlinePlaylistSyncMgr
{
public:
    static COnlinePlaylistSyncMgr& GetInstance();

    void Load(const std::wstring& config_path);
    void Save(const std::wstring& config_path = L"");

    std::wstring GetNcmCliPath() const;
    void SetNcmCliPath(const std::wstring& cli_path);

    std::vector<SyncedPlaylistConfig> GetSyncedPlaylists() const;
    bool FindSyncedPlaylistByLocalPath(const std::wstring& local_playlist_path, SyncedPlaylistConfig& out_cfg) const;
    bool FindSyncedPlaylistByRemoteId(const std::wstring& platform, const std::wstring& original_id, SyncedPlaylistConfig& out_cfg) const;
    bool IsSyncedPlaylist(const std::wstring& local_playlist_path) const;
    bool RenameSyncedPlaylist(const std::wstring& old_local_path, const std::wstring& new_local_path);

    // 拉取云端歌单列表（created + collected）
    bool FetchRemotePlaylists(std::vector<OnlinePlaylistInfo>& out_list, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr);

    // 同步指定云端歌单到本地 .playlist（纯云端镜像，移除已不存在的旧条目但绝不删除磁盘本地文件）
    bool SyncPlaylist(const OnlinePlaylistInfo& remote_pl, std::wstring& out_local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr);
    bool SyncPlaylistDetailed(const OnlinePlaylistInfo& remote_pl, std::wstring& out_local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg, OnlineSyncDetailedCallback detail_cb = nullptr, const std::atomic<bool>* cancel_flag = nullptr);

    // 刷新已有同步歌单
    bool RefreshSyncedPlaylist(const std::wstring& local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg, OnlineSyncProgressCallback progress_cb = nullptr);
    bool RefreshSyncedPlaylistDetailed(const std::wstring& local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg, OnlineSyncDetailedCallback detail_cb = nullptr, const std::atomic<bool>* cancel_flag = nullptr);

    // 从标准 JSON 或导出的 ncm-cli JSON 文件导入/同步
    bool ImportFromJsonFile(const std::wstring& json_file_path, std::wstring& out_local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg);
    bool ImportFromJsonFileDetailed(const std::wstring& json_file_path, std::wstring& out_local_playlist_path, OnlineSyncMergeStats& out_stats, std::wstring& err_msg, OnlineSyncDetailedCallback detail_cb = nullptr, const std::atomic<bool>* cancel_flag = nullptr);

    // 当全局绑定发生变更（绑定/重新关联/解除关联）时，同步更新所有非同步本地播放列表：
    // - splits_to_insert: 需要拆分回普通本地条目的 (uri, old_local_song) 列表（用于解除关联或重新关联时的旧文件）
    // - run_upgrade: 是否扫描并把已关联的普通本地条目自动升级为云端占位曲目
    void PropagateBindingChangesToLocalPlaylists(
        const std::vector<std::pair<std::wstring, SongInfo>>& splits_to_insert,
        bool run_upgrade);

    // 纯逻辑工具方法（便于单元测试）
    static bool ParseStandardPlaylistJson(const std::string& json_utf8, std::wstring& out_playlist_name, std::wstring& out_platform, std::vector<OnlineTrackMeta>& out_tracks, std::wstring& err_msg);
    static std::vector<SongInfo> MergeSyncedPlaylist(const std::vector<SongInfo>& existing_songs, const std::vector<OnlineTrackMeta>& remote_tracks, const std::wstring& platform, OnlineSyncMergeStats& stats);
    static std::wstring SanitizePlaylistFileName(const std::wstring& name);

private:
    COnlinePlaylistSyncMgr() = default;

    std::wstring ResolveLocalPlaylistPath(const SyncedPlaylistConfig& cfg) const;
    void UpsertSyncedConfig(const SyncedPlaylistConfig& cfg);
    static std::int64_t GetCurrentTimestamp();

    std::wstring m_config_path;
    std::wstring m_ncm_cli_path{ L"ncm-cli" };
    std::vector<SyncedPlaylistConfig> m_synced_playlists;
    mutable std::shared_mutex m_mutex;
};
