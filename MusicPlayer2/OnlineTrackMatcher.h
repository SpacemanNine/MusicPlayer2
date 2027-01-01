#pragma once
#include "SongInfo.h"
#include <string>
#include <vector>

struct OnlineMatchCandidate
{
    SongInfo local_song;
    int score{};               // 0 - 100
    std::wstring reason;       // 匹配说明（如 ID 精确匹配 / 标题+歌手+时长）
};

struct OnlineTrackMatchEntry
{
    SongInfo online_song;
    std::vector<OnlineMatchCandidate> candidates;  // 按分数降序排列（最多保留前 5 个）
    int selected_candidate{ -1 };                  // 当前选中的候选索引，-1 表示未选择
    std::wstring manual_local_path;                // 用户手动选择的本地文件路径
    int manual_cue_track{};                        // 用户手动选择 CUE 分轨时的音轨号
    std::wstring manual_display_name;              // 用户手动选择项的展示名
    bool checked{ false };                         // 预览框默认是否勾选应用

    bool HasLocalSelection() const
    {
        return !manual_local_path.empty()
            || (selected_candidate >= 0 && selected_candidate < static_cast<int>(candidates.size()));
    }

    std::wstring GetSelectedLocalPath() const
    {
        if (!manual_local_path.empty())
            return manual_local_path;
        if (selected_candidate >= 0 && selected_candidate < static_cast<int>(candidates.size()))
            return candidates[selected_candidate].local_song.file_path;
        return std::wstring();
    }

    int GetSelectedCueTrack() const
    {
        if (!manual_local_path.empty())
            return manual_cue_track;
        if (selected_candidate >= 0 && selected_candidate < static_cast<int>(candidates.size()))
        {
            const auto& s = candidates[selected_candidate].local_song;
            return s.is_cue ? s.track : 0;
        }
        return 0;
    }

    int GetTopScore() const
    {
        if (!manual_local_path.empty())
            return 100;
        if (selected_candidate >= 0 && selected_candidate < static_cast<int>(candidates.size()))
            return candidates[selected_candidate].score;
        return 0;
    }
};

class COnlineTrackMatcher
{
public:
    static constexpr int HIGH_CONFIDENCE_THRESHOLD = 85;
    static constexpr int MIN_CANDIDATE_SCORE = 60;

    // 针对给定的一批占位曲目，从本地曲目列表中扫描并打分匹配
    static std::vector<OnlineTrackMatchEntry> MatchTracks(
        const std::vector<SongInfo>& online_placeholders,
        const std::vector<SongInfo>& local_library);

    // 便捷入口：直接扫描当前 CSongDataManager 媒体库中的全部本地歌曲
    static std::vector<OnlineTrackMatchEntry> MatchAgainstMediaLib(
        const std::vector<SongInfo>& online_placeholders);

    // 纯计算方法（便于单元测试）
    static int ScorePair(const SongInfo& online_song, const SongInfo& local_song, std::wstring& out_reason);
    static std::wstring NormalizeText(const std::wstring& input);
    static std::wstring StripBracketedSuffix(const std::wstring& normalized);
    static std::vector<std::wstring> SplitArtists(const std::wstring& artist_str);
    static double LevenshteinSimilarity(const std::wstring& a, const std::wstring& b);
};
