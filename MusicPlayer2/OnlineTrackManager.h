#pragma once
#include "SongInfo.h"
#include <atomic>
#include <cstdint>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct OnlineTrackMeta
{
    std::wstring platform;       // e.g. L"netease"
    std::wstring original_id;    // e.g. L"2052434382"
    std::wstring encrypted_id;   // e.g. L"A8DC6A86C67D231739D1FF8768DEDA78"
    std::wstring title;
    std::wstring artist;
    std::wstring album;
    int duration_ms{};
    std::wstring cover_url;
    std::wstring jump_url;       // e.g. L"orpheus://song/2052434382"
    std::wstring web_url;        // e.g. L"https://music.163.com/#/song?id=2052434382"
    bool visible{ true };
};

struct OnlineTrackBinding
{
    std::wstring local_path;
    int cue_track{};
    std::string bind_type{ "manual" };  // "auto" or "manual"
    std::int64_t updated_at{};
};

enum class OnlinePlaylistFilterMode
{
    ALL = 0,
    PLAYABLE_ONLY,
    UNBOUND_ONLY
};

class COnlineTrackManager
{
public:
    static COnlineTrackManager& GetInstance();

    void Load(const std::wstring& file_path);
    void Save(const std::wstring& file_path);
    void SaveIfModified();
    bool IsModified() const;

    // 播放列表筛选模式（全部 / 仅可播放 / 仅缺本地占位）
    OnlinePlaylistFilterMode GetFilterMode() const;
    void SetFilterMode(OnlinePlaylistFilterMode mode);
    bool MatchesFilter(const SongInfo& song) const;

    // 虚拟 URI 识别与解析（严格区分于 CCommon::IsURL 的流媒体地址）
    static bool IsOnlinePlaceholderUri(const std::wstring& path);
    static bool ParseOnlineUri(const std::wstring& uri, std::wstring& platform, std::wstring& original_id);
    static std::wstring MakeOnlineUri(const std::wstring& platform, const std::wstring& original_id);
    static std::wstring GetDefaultWebUrl(const std::wstring& uri);
    static std::wstring GetDefaultJumpUrl(const std::wstring& uri);
    static std::wstring GetPlatformDisplayName(const std::wstring& platform);

    // 全局共享绑定管理
    bool HasBinding(const std::wstring& uri) const;
    bool GetBinding(const std::wstring& uri, OnlineTrackBinding& out) const;
    bool IsPlayablePlaceholder(const std::wstring& uri) const;
    bool IsUnboundPlaceholder(const std::wstring& uri) const;
    bool IsSongPlayable(const SongInfo& song) const;

    void SetBinding(const std::wstring& uri, const std::wstring& local_path, int cue_track = 0, const std::string& bind_type = "manual");
    bool RemoveBinding(const std::wstring& uri);

    // 在线元数据缓存管理
    void SetOnlineMeta(const std::wstring& uri, const OnlineTrackMeta& meta);
    bool GetOnlineMeta(const std::wstring& uri, OnlineTrackMeta& out) const;
    std::wstring GetWebUrl(const std::wstring& uri) const;
    std::wstring GetJumpUrl(const std::wstring& uri) const;

    std::unordered_map<std::wstring, OnlineTrackBinding> GetAllBindings() const;

    // 模型 1 透明代理：将占位曲目解析为绑定的真实本地曲目
    bool ResolveLocalSong(const SongInfo& song, SongInfo& resolved_out) const;
    SongInfo ResolveForPlayback(const SongInfo& song) const;
    std::wstring ResolveFilePath(const std::wstring& path) const;

    // 跨占位/本地逻辑去重与自动关联/解绑拆分辅助
    static std::wstring NormalizeLocalPathForCompare(const std::wstring& path);
    static std::wstring MakeLocalTrackKey(const std::wstring& norm_path, int cue_track);
    bool GetBoundLocalKey(const std::wstring& uri, std::wstring& out_norm_path, int& out_cue_track) const;
    static bool GetPlainLocalKey(const SongInfo& song, std::wstring& out_norm_path, int& out_cue_track);
    bool IsBoundPlaceholderMatchingLocal(const SongInfo& a, const SongInfo& b) const;
    int DeduplicateBoundLocalSongs(std::vector<SongInfo>& songs, int* cur_index = nullptr) const;
    bool FindLatestBoundUriForLocalKey(const std::wstring& norm_path, int cue_track, std::wstring& out_uri) const;
    bool FindLatestBoundUriForLocalSong(const SongInfo& song, std::wstring& out_uri) const;
    SongInfo MakePlaceholderSongForUri(const std::wstring& uri) const;
    SongInfo BuildLocalSongFromBinding(const OnlineTrackBinding& binding) const;
    int UpgradeBoundLocalSongsInList(std::vector<SongInfo>& songs, int* cur_index = nullptr) const;
    int SplitUnboundUriInList(std::vector<SongInfo>& songs, const std::wstring& uri, const SongInfo& old_local_song, int* cur_index = nullptr) const;

    // 用在线元数据和本地绑定信息补全播放列表项（保持 file_path 为虚拟 URI 不变）
    void EnrichSongInfo(SongInfo& song) const;
    void EnrichPlaylistSongs(std::vector<SongInfo>& songs) const;

    // 外部打开辅助
    void OpenInBrowser(const std::wstring& uri) const;
    void OpenInClientApp(const std::wstring& uri) const;

private:
    COnlineTrackManager() = default;

    static std::wstring NormalizePlatform(const std::wstring& platform);
    static std::int64_t GetCurrentTimestamp();

    std::wstring m_file_path;
    std::unordered_map<std::wstring, OnlineTrackBinding> m_bindings;
    std::unordered_map<std::wstring, OnlineTrackMeta> m_online_meta;
    std::atomic<bool> m_modified{ false };
    std::atomic<OnlinePlaylistFilterMode> m_filter_mode{ OnlinePlaylistFilterMode::ALL };
    mutable std::shared_mutex m_mutex;
};
