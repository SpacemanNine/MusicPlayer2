#include "stdafx.h"
#include "OnlineTrackMatcher.h"
#include "OnlineTrackManager.h"
#include "SongDataManager.h"
#include "FilePathHelper.h"
#include "Common.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace
{
    bool IsSeparatingPunct(wchar_t ch)
    {
        return ch == L' ' || ch == L'\t' || ch == L'-' || ch == L'_'
            || ch == L',' || ch == L'.' || ch == L'!' || ch == L'?'
            || ch == L':' || ch == L';' || ch == L'\'' || ch == L'"'
            || ch == L'~' || ch == L'/' || ch == L'\\'
            || ch == L'・' || ch == L'·' || ch == L'、' || ch == L'，'
            || ch == L'。' || ch == L'！' || ch == L'？' || ch == L'：'
            || ch == L'；' || ch == L'～' || ch == L'—' || ch == L'–'
            || ch == L'「' || ch == L'」' || ch == L'『' || ch == L'』'
            || ch == L'《' || ch == L'》' || ch == L'【' || ch == L'】';
    }

    std::wstring CompactNoSpaces(const std::wstring& s)
    {
        std::wstring out;
        out.reserve(s.size());
        for (wchar_t ch : s)
        {
            if (ch != L' ')
                out.push_back(ch);
        }
        return out;
    }

    std::wstring StripLeadingTrackNumber(const std::wstring& stem)
    {
        size_t i = 0;
        while (i < stem.size() && iswdigit(stem[i]))
            ++i;
        if (i > 0 && i <= 3 && i < stem.size())
        {
            size_t j = i;
            while (j < stem.size() && (stem[j] == L' ' || stem[j] == L'.' || stem[j] == L'-' || stem[j] == L'_'))
                ++j;
            if (j > i && j < stem.size())
                return stem.substr(j);
        }
        return stem;
    }

    double ComputeArtistSimilarity(const std::vector<std::wstring>& a_list, const std::vector<std::wstring>& b_list)
    {
        if (a_list.empty() || b_list.empty())
            return 0.0;

        int matched_a = 0;
        for (const auto& a : a_list)
        {
            double best = 0.0;
            for (const auto& b : b_list)
            {
                if (a == b)
                {
                    best = 1.0;
                    break;
                }
                if (a.size() >= 2 && b.size() >= 2 && (a.find(b) != std::wstring::npos || b.find(a) != std::wstring::npos))
                {
                    best = (std::max)(best, 0.9);
                }
                else
                {
                    best = (std::max)(best, COnlineTrackMatcher::LevenshteinSimilarity(a, b));
                }
            }
            if (best >= 0.8)
                matched_a++;
        }

        double ratio_a = static_cast<double>(matched_a) / static_cast<double>(a_list.size());
        int matched_b = 0;
        for (const auto& b : b_list)
        {
            for (const auto& a : a_list)
            {
                if (a == b || (a.size() >= 2 && b.size() >= 2 && (a.find(b) != std::wstring::npos || b.find(a) != std::wstring::npos))
                    || COnlineTrackMatcher::LevenshteinSimilarity(a, b) >= 0.8)
                {
                    matched_b++;
                    break;
                }
            }
        }
        double ratio_b = static_cast<double>(matched_b) / static_cast<double>(b_list.size());
        return (std::max)(ratio_a, ratio_b);
    }
}

std::wstring COnlineTrackMatcher::NormalizeText(const std::wstring& input)
{
    std::wstring out;
    out.reserve(input.size());
    bool prev_space = true;

    for (wchar_t ch : input)
    {
        // 全角空格 -> 半角空格
        if (ch == 0x3000)
            ch = L' ';
        // 全角 ASCII（！..～）-> 半角 ASCII
        else if (ch >= 0xFF01 && ch <= 0xFF5E)
            ch = static_cast<wchar_t>(ch - 0xFEE0);

        ch = static_cast<wchar_t>(towlower(ch));

        if (ch == L'(' || ch == L')' || ch == L'[' || ch == L']')
        {
            out.push_back(ch);
            prev_space = false;
            continue;
        }

        if (IsSeparatingPunct(ch))
        {
            if (!prev_space)
            {
                out.push_back(L' ');
                prev_space = true;
            }
        }
        else
        {
            out.push_back(ch);
            prev_space = false;
        }
    }

    while (!out.empty() && out.back() == L' ')
        out.pop_back();
    return out;
}

std::wstring COnlineTrackMatcher::StripBracketedSuffix(const std::wstring& normalized)
{
    std::wstring out;
    out.reserve(normalized.size());
    int paren_depth = 0;
    int bracket_depth = 0;
    for (wchar_t ch : normalized)
    {
        if (ch == L'(') { paren_depth++; continue; }
        if (ch == L')') { if (paren_depth > 0) paren_depth--; continue; }
        if (ch == L'[') { bracket_depth++; continue; }
        if (ch == L']') { if (bracket_depth > 0) bracket_depth--; continue; }
        if (paren_depth == 0 && bracket_depth == 0)
            out.push_back(ch);
    }
    // 清理多余空格
    std::wstring cleaned;
    bool prev_space = true;
    for (wchar_t ch : out)
    {
        if (ch == L' ')
        {
            if (!prev_space)
            {
                cleaned.push_back(L' ');
                prev_space = true;
            }
        }
        else
        {
            cleaned.push_back(ch);
            prev_space = false;
        }
    }
    while (!cleaned.empty() && cleaned.back() == L' ')
        cleaned.pop_back();
    return cleaned.empty() ? normalized : cleaned;
}

std::vector<std::wstring> COnlineTrackMatcher::SplitArtists(const std::wstring& artist_str)
{
    std::vector<std::wstring> tokens;
    std::wstring cur;
    auto flush_cur = [&]() {
        std::wstring norm = NormalizeText(cur);
        // 去掉开头的 feat / ft
        if (norm.rfind(L"feat ", 0) == 0)
            norm = norm.substr(5);
        else if (norm.rfind(L"ft ", 0) == 0)
            norm = norm.substr(3);
        if (!norm.empty())
            tokens.push_back(std::move(norm));
        cur.clear();
    };

    for (wchar_t ch : artist_str)
    {
        if (ch == L'/' || ch == L'、' || ch == L';' || ch == L'；' || ch == L'&' || ch == L',' || ch == L'，')
        {
            flush_cur();
        }
        else
        {
            cur.push_back(ch);
        }
    }
    flush_cur();
    return tokens;
}

double COnlineTrackMatcher::LevenshteinSimilarity(const std::wstring& a, const std::wstring& b)
{
    if (a.empty() && b.empty())
        return 1.0;
    if (a.empty() || b.empty())
        return 0.0;
    if (a == b)
        return 1.0;

    const size_t n = a.size();
    const size_t m = b.size();
    // 长度差异过大时快速剪枝
    const size_t max_len = (std::max)(n, m);
    const size_t min_len = (std::min)(n, m);
    if (min_len * 3 < max_len)
        return 0.0;

    std::vector<size_t> prev(m + 1), curr(m + 1);
    for (size_t j = 0; j <= m; ++j)
        prev[j] = j;

    for (size_t i = 1; i <= n; ++i)
    {
        curr[0] = i;
        for (size_t j = 1; j <= m; ++j)
        {
            size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            curr[j] = (std::min)({ prev[j] + 1, curr[j - 1] + 1, prev[j - 1] + cost });
        }
        prev.swap(curr);
    }

    size_t dist = prev[m];
    return 1.0 - static_cast<double>(dist) / static_cast<double>(max_len);
}

int COnlineTrackMatcher::ScorePair(const SongInfo& online_song, const SongInfo& local_song, std::wstring& out_reason)
{
    out_reason.clear();

    // 1. 网易云 song_id 精确匹配
    unsigned __int64 online_nid = online_song.song_id_netease;
    if (online_nid == 0)
    {
        std::wstring plat, oid;
        if (COnlineTrackManager::ParseOnlineUri(online_song.file_path, plat, oid) && plat == L"netease")
            online_nid = _wcstoui64(oid.c_str(), nullptr, 10);
    }
    if (online_nid != 0 && local_song.song_id_netease == online_nid)
    {
        out_reason = L"ID";
        return 100;
    }

    // 2. 标题相似度（最高 55 分）
    std::wstring on_title = NormalizeText(online_song.title);
    std::wstring on_title_base = StripBracketedSuffix(on_title);
    std::wstring on_title_compact = CompactNoSpaces(on_title_base);

    std::wstring loc_title_raw = local_song.title;
    bool using_filename = loc_title_raw.empty();
    std::wstring file_stem = StripLeadingTrackNumber(CFilePathHelper(local_song.file_path).GetFileNameWithoutExtension());
    if (using_filename)
        loc_title_raw = file_stem;

    std::wstring loc_title = NormalizeText(loc_title_raw);
    std::wstring loc_title_base = StripBracketedSuffix(loc_title);
    std::wstring loc_title_compact = CompactNoSpaces(loc_title_base);
    std::wstring file_stem_norm = NormalizeText(file_stem);

    double title_sim = 0.0;
    int title_score = 0;
    if (!on_title.empty())
    {
        if (on_title == loc_title || (!on_title_compact.empty() && on_title_compact == CompactNoSpaces(loc_title)))
        {
            title_sim = 1.0;
            title_score = 55;
        }
        else if (!on_title_base.empty() && (on_title_base == loc_title_base || on_title_compact == loc_title_compact))
        {
            // 去括号后一致（可能是版本后缀差异，如 Live / Remaster）
            title_sim = 0.88;
            title_score = 46;
        }
        else
        {
            double sim1 = LevenshteinSimilarity(on_title, loc_title);
            double sim2 = LevenshteinSimilarity(on_title_base, loc_title_base);
            double sim_fn = (!file_stem_norm.empty() && file_stem_norm.find(on_title_base) != std::wstring::npos && on_title_base.size() >= 3) ? 0.85 : 0.0;
            title_sim = (std::max)({ sim1, sim2 * 0.95, sim_fn });
            title_score = static_cast<int>(std::round(title_sim * 52.0));
        }
    }

    // 标题差距过大直接剪枝
    if (title_score < 28)
        return title_score;

    // 3. 艺术家相似度（最高 25 分）
    int artist_score = 0;
    auto on_artists = SplitArtists(online_song.artist);
    auto loc_artists = SplitArtists(local_song.artist);
    if (!on_artists.empty() && !loc_artists.empty())
    {
        double art_sim = ComputeArtistSimilarity(on_artists, loc_artists);
        artist_score = static_cast<int>(std::round(art_sim * 25.0));
    }
    else if (!on_artists.empty() && !file_stem_norm.empty())
    {
        // 本地缺少艺术家标签时尝试从文件名中找艺术家
        for (const auto& a : on_artists)
        {
            if (a.size() >= 2 && file_stem_norm.find(a) != std::wstring::npos)
            {
                artist_score = 18;
                break;
            }
        }
    }

    // 4. 时长差异加减分（-12 ~ +15）
    int dur_score = 0;
    int on_ms = online_song.length().toInt();
    int loc_ms = local_song.length().toInt();
    if (on_ms > 0 && loc_ms > 0)
    {
        int diff = std::abs(on_ms - loc_ms);
        if (diff <= 3000)
            dur_score = 15;
        else if (diff <= 8000)
            dur_score = 8;
        else if (diff > 20000)
            dur_score = -12;
    }

    // 5. 专辑相似度（最高 10 分）
    int album_score = 0;
    std::wstring on_album = StripBracketedSuffix(NormalizeText(online_song.album));
    std::wstring loc_album = StripBracketedSuffix(NormalizeText(local_song.album));
    if (!on_album.empty() && !loc_album.empty())
    {
        double alb_sim = (on_album == loc_album) ? 1.0 : LevenshteinSimilarity(on_album, loc_album);
        if (alb_sim >= 0.75)
            album_score = static_cast<int>(std::round(alb_sim * 10.0));
    }

    int total = title_score + artist_score + dur_score + album_score;
    total = (std::max)(0, (std::min)(100, total));

    std::vector<std::wstring> reasons;
    if (title_score >= 46) reasons.push_back(L"Title");
    if (artist_score >= 18) reasons.push_back(L"Artist");
    if (dur_score >= 8) reasons.push_back(L"Duration");
    if (album_score >= 7) reasons.push_back(L"Album");
    for (size_t i = 0; i < reasons.size(); ++i)
    {
        if (i > 0) out_reason += L"+";
        out_reason += reasons[i];
    }
    return total;
}

std::vector<OnlineTrackMatchEntry> COnlineTrackMatcher::MatchTracks(
    const std::vector<SongInfo>& online_placeholders,
    const std::vector<SongInfo>& local_library)
{
    std::vector<OnlineTrackMatchEntry> results;
    results.reserve(online_placeholders.size());

    for (const auto& online_song : online_placeholders)
    {
        if (!COnlineTrackManager::IsOnlinePlaceholderUri(online_song.file_path))
            continue;

        OnlineTrackMatchEntry entry;
        entry.online_song = online_song;

        for (const auto& local_song : local_library)
        {
            if (local_song.file_path.empty()
                || COnlineTrackManager::IsOnlinePlaceholderUri(local_song.file_path)
                || CCommon::IsURL(local_song.file_path))
                continue;

            std::wstring reason;
            int score = ScorePair(online_song, local_song, reason);
            if (score >= MIN_CANDIDATE_SCORE)
            {
                OnlineMatchCandidate cand;
                cand.local_song = local_song;
                cand.score = score;
                cand.reason = std::move(reason);
                entry.candidates.push_back(std::move(cand));
            }
        }

        std::sort(entry.candidates.begin(), entry.candidates.end(),
            [](const OnlineMatchCandidate& a, const OnlineMatchCandidate& b) {
                if (a.score != b.score)
                    return a.score > b.score;
                return a.local_song.bitrate > b.local_song.bitrate;
            });

        if (entry.candidates.size() > 5)
            entry.candidates.resize(5);

        if (!entry.candidates.empty())
        {
            entry.selected_candidate = 0;
            entry.checked = (entry.candidates[0].score >= HIGH_CONFIDENCE_THRESHOLD);
        }

        results.push_back(std::move(entry));
    }

    return results;
}

std::vector<OnlineTrackMatchEntry> COnlineTrackMatcher::MatchAgainstMediaLib(
    const std::vector<SongInfo>& online_placeholders)
{
    std::vector<SongInfo> local_library;
    CSongDataManager::GetInstance().GetSongData([&](const CSongDataManager::SongDataMap& data_map) {
        local_library.reserve(data_map.size());
        for (const auto& kv : data_map)
        {
            if (!kv.second.file_path.empty()
                && !COnlineTrackManager::IsOnlinePlaceholderUri(kv.second.file_path)
                && !CCommon::IsURL(kv.second.file_path)
                && CCommon::FileExist(kv.second.file_path))
            {
                local_library.push_back(kv.second);
            }
        }
    });

    return MatchTracks(online_placeholders, local_library);
}
