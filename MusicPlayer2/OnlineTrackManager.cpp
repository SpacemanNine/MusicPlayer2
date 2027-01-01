#include "stdafx.h"
#include "OnlineTrackManager.h"
#include "Common.h"
#include "SongDataManager.h"
#include "nlohmann/json.hpp"
#include <chrono>

using json = nlohmann::json;

namespace
{
    std::wstring ToLowerCopy(const std::wstring& s)
    {
        std::wstring out = s;
        std::transform(out.begin(), out.end(), out.begin(), [](wchar_t ch) {
            return static_cast<wchar_t>(towlower(ch));
        });
        return out;
    }

    bool StartsWithNoCase(const std::wstring& text, const std::wstring& prefix)
    {
        if (text.size() < prefix.size())
            return false;
        for (size_t i = 0; i < prefix.size(); ++i)
        {
            if (towlower(text[i]) != towlower(prefix[i]))
                return false;
        }
        return true;
    }
}

COnlineTrackManager& COnlineTrackManager::GetInstance()
{
    static COnlineTrackManager instance;
    return instance;
}

OnlinePlaylistFilterMode COnlineTrackManager::GetFilterMode() const
{
    return m_filter_mode.load();
}

void COnlineTrackManager::SetFilterMode(OnlinePlaylistFilterMode mode)
{
    m_filter_mode.store(mode);
}

bool COnlineTrackManager::MatchesFilter(const SongInfo& song) const
{
    auto mode = m_filter_mode.load();
    if (mode == OnlinePlaylistFilterMode::ALL)
        return true;
    bool unbound = IsUnboundPlaceholder(song.file_path);
    if (mode == OnlinePlaylistFilterMode::PLAYABLE_ONLY)
        return !unbound;
    if (mode == OnlinePlaylistFilterMode::UNBOUND_ONLY)
        return unbound;
    return true;
}

std::wstring COnlineTrackManager::NormalizePlatform(const std::wstring& platform)
{
    return ToLowerCopy(platform);
}

std::int64_t COnlineTrackManager::GetCurrentTimestamp()
{
    auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}

bool COnlineTrackManager::IsOnlinePlaceholderUri(const std::wstring& path)
{
    if (path.empty())
        return false;
    return StartsWithNoCase(path, L"netease://song/")
        || StartsWithNoCase(path, L"qqmusic://song/")
        || StartsWithNoCase(path, L"spotify://track/")
        || StartsWithNoCase(path, L"online://");
}

bool COnlineTrackManager::ParseOnlineUri(const std::wstring& uri, std::wstring& platform, std::wstring& original_id)
{
    platform.clear();
    original_id.clear();
    if (!IsOnlinePlaceholderUri(uri))
        return false;

    size_t scheme_pos = uri.find(L"://");
    if (scheme_pos == std::wstring::npos)
        return false;

    std::wstring scheme = NormalizePlatform(uri.substr(0, scheme_pos));
    std::wstring rest = uri.substr(scheme_pos + 3);

    if (scheme == L"online")
    {
        // Format: online://<platform>/song/<id> or online://<platform>/<id>
        size_t p1 = rest.find(L'/');
        if (p1 == std::wstring::npos)
            return false;
        platform = NormalizePlatform(rest.substr(0, p1));
        std::wstring tail = rest.substr(p1 + 1);
        size_t p2 = tail.rfind(L'/');
        original_id = (p2 == std::wstring::npos) ? tail : tail.substr(p2 + 1);
    }
    else
    {
        // Format: netease://song/<id>, qqmusic://song/<id>, spotify://track/<id>
        platform = scheme;
        size_t slash = rest.rfind(L'/');
        if (slash == std::wstring::npos || slash + 1 >= rest.size())
            return false;
        original_id = rest.substr(slash + 1);
    }

    return !platform.empty() && !original_id.empty();
}

std::wstring COnlineTrackManager::MakeOnlineUri(const std::wstring& platform, const std::wstring& original_id)
{
    std::wstring norm_platform = NormalizePlatform(platform);
    if (norm_platform.empty() || original_id.empty())
        return std::wstring();
    if (norm_platform == L"spotify")
        return L"spotify://track/" + original_id;
    if (norm_platform == L"netease" || norm_platform == L"qqmusic")
        return norm_platform + L"://song/" + original_id;
    return L"online://" + norm_platform + L"/song/" + original_id;
}

std::wstring COnlineTrackManager::GetDefaultWebUrl(const std::wstring& uri)
{
    std::wstring platform, original_id;
    if (!ParseOnlineUri(uri, platform, original_id))
        return std::wstring();
    if (platform == L"netease")
        return L"https://music.163.com/#/song?id=" + original_id;
    if (platform == L"qqmusic")
        return L"https://y.qq.com/n/ryqq/songDetail/" + original_id;
    if (platform == L"spotify")
        return L"https://open.spotify.com/track/" + original_id;
    return std::wstring();
}

std::wstring COnlineTrackManager::GetDefaultJumpUrl(const std::wstring& uri)
{
    std::wstring platform, original_id;
    if (!ParseOnlineUri(uri, platform, original_id))
        return std::wstring();
    if (platform == L"netease")
        return L"orpheus://song/" + original_id;
    return std::wstring();
}

std::wstring COnlineTrackManager::GetPlatformDisplayName(const std::wstring& platform)
{
    std::wstring norm = NormalizePlatform(platform);
    if (norm == L"netease")
        return L"NetEase Cloud Music";
    if (norm == L"qqmusic")
        return L"QQ Music";
    if (norm == L"spotify")
        return L"Spotify";
    return platform;
}

void COnlineTrackManager::Load(const std::wstring& file_path)
{
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_file_path = file_path;
    m_bindings.clear();
    m_online_meta.clear();
    m_modified = false;

    std::string content;
    if (!CCommon::GetFileContent(file_path.c_str(), content) || content.empty())
        return;

    try
    {
        json root = json::parse(content);

        if (root.contains("bindings") && root["bindings"].is_object())
        {
            for (auto it = root["bindings"].begin(); it != root["bindings"].end(); ++it)
            {
                if (!it.value().is_object())
                    continue;
                std::wstring uri = CCommon::StrToUnicode(it.key(), CodeType::UTF8);
                OnlineTrackBinding binding;
                binding.local_path = CCommon::StrToUnicode(it.value().value("local_path", std::string()), CodeType::UTF8);
                binding.cue_track = it.value().value("cue_track", 0);
                binding.bind_type = it.value().value("bind_type", std::string("manual"));
                binding.updated_at = it.value().value("updated_at", static_cast<std::int64_t>(0));
                if (!uri.empty() && !binding.local_path.empty())
                {
                    m_bindings[uri] = std::move(binding);
                }
            }
        }

        if (root.contains("online_meta") && root["online_meta"].is_object())
        {
            for (auto it = root["online_meta"].begin(); it != root["online_meta"].end(); ++it)
            {
                if (!it.value().is_object())
                    continue;
                std::wstring uri = CCommon::StrToUnicode(it.key(), CodeType::UTF8);
                OnlineTrackMeta meta;
                meta.platform = CCommon::StrToUnicode(it.value().value("platform", std::string()), CodeType::UTF8);
                meta.original_id = CCommon::StrToUnicode(it.value().value("original_id", std::string()), CodeType::UTF8);
                meta.encrypted_id = CCommon::StrToUnicode(it.value().value("encrypted_id", std::string()), CodeType::UTF8);
                meta.title = CCommon::StrToUnicode(it.value().value("title", std::string()), CodeType::UTF8);
                meta.artist = CCommon::StrToUnicode(it.value().value("artist", std::string()), CodeType::UTF8);
                meta.album = CCommon::StrToUnicode(it.value().value("album", std::string()), CodeType::UTF8);
                meta.duration_ms = it.value().value("duration_ms", 0);
                meta.cover_url = CCommon::StrToUnicode(it.value().value("cover_url", std::string()), CodeType::UTF8);
                meta.jump_url = CCommon::StrToUnicode(it.value().value("jump_url", std::string()), CodeType::UTF8);
                meta.web_url = CCommon::StrToUnicode(it.value().value("web_url", std::string()), CodeType::UTF8);
                meta.visible = it.value().value("visible", true);
                if (!uri.empty())
                {
                    m_online_meta[uri] = std::move(meta);
                }
            }
        }
    }
    catch (const std::exception&)
    {
        // Ignore malformed JSON to avoid crashing startup
    }
}

void COnlineTrackManager::Save(const std::wstring& file_path)
{
    std::wstring target_path = file_path.empty() ? m_file_path : file_path;
    if (target_path.empty())
        return;

    json root;
    root["version"] = 1;
    root["bindings"] = json::object();
    root["online_meta"] = json::object();

    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        for (const auto& kv : m_bindings)
        {
            std::string key = CCommon::UnicodeToStr(kv.first, CodeType::UTF8_NO_BOM);
            root["bindings"][key] = {
                { "local_path", CCommon::UnicodeToStr(kv.second.local_path, CodeType::UTF8_NO_BOM) },
                { "cue_track", kv.second.cue_track },
                { "bind_type", kv.second.bind_type },
                { "updated_at", kv.second.updated_at }
            };
        }

        for (const auto& kv : m_online_meta)
        {
            std::string key = CCommon::UnicodeToStr(kv.first, CodeType::UTF8_NO_BOM);
            root["online_meta"][key] = {
                { "platform", CCommon::UnicodeToStr(kv.second.platform, CodeType::UTF8_NO_BOM) },
                { "original_id", CCommon::UnicodeToStr(kv.second.original_id, CodeType::UTF8_NO_BOM) },
                { "encrypted_id", CCommon::UnicodeToStr(kv.second.encrypted_id, CodeType::UTF8_NO_BOM) },
                { "title", CCommon::UnicodeToStr(kv.second.title, CodeType::UTF8_NO_BOM) },
                { "artist", CCommon::UnicodeToStr(kv.second.artist, CodeType::UTF8_NO_BOM) },
                { "album", CCommon::UnicodeToStr(kv.second.album, CodeType::UTF8_NO_BOM) },
                { "duration_ms", kv.second.duration_ms },
                { "cover_url", CCommon::UnicodeToStr(kv.second.cover_url, CodeType::UTF8_NO_BOM) },
                { "jump_url", CCommon::UnicodeToStr(kv.second.jump_url, CodeType::UTF8_NO_BOM) },
                { "web_url", CCommon::UnicodeToStr(kv.second.web_url, CodeType::UTF8_NO_BOM) },
                { "visible", kv.second.visible }
            };
        }
    }

    std::ofstream ofs(target_path, std::ios::binary | std::ios::trunc);
    if (ofs.is_open())
    {
        std::string serialized = root.dump(2);
        ofs.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        ofs.close();
        m_modified = false;
    }
}

void COnlineTrackManager::SaveIfModified()
{
    if (m_modified && !m_file_path.empty())
    {
        Save(m_file_path);
    }
}

bool COnlineTrackManager::IsModified() const
{
    return m_modified;
}

bool COnlineTrackManager::HasBinding(const std::wstring& uri) const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    auto it = m_bindings.find(uri);
    return it != m_bindings.end() && !it->second.local_path.empty();
}

bool COnlineTrackManager::GetBinding(const std::wstring& uri, OnlineTrackBinding& out) const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    auto it = m_bindings.find(uri);
    if (it == m_bindings.end() || it->second.local_path.empty())
        return false;
    out = it->second;
    return true;
}

bool COnlineTrackManager::IsPlayablePlaceholder(const std::wstring& uri) const
{
    if (!IsOnlinePlaceholderUri(uri))
        return false;
    OnlineTrackBinding binding;
    if (!GetBinding(uri, binding))
        return false;
    return CCommon::FileExist(binding.local_path);
}

bool COnlineTrackManager::IsUnboundPlaceholder(const std::wstring& uri) const
{
    if (!IsOnlinePlaceholderUri(uri))
        return false;
    return !IsPlayablePlaceholder(uri);
}

bool COnlineTrackManager::IsSongPlayable(const SongInfo& song) const
{
    if (song.file_path.empty())
        return false;
    if (IsOnlinePlaceholderUri(song.file_path))
        return IsPlayablePlaceholder(song.file_path);
    return true;
}

void COnlineTrackManager::SetBinding(const std::wstring& uri, const std::wstring& local_path, int cue_track, const std::string& bind_type)
{
    if (!IsOnlinePlaceholderUri(uri) || local_path.empty())
        return;

    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        OnlineTrackBinding binding;
        binding.local_path = local_path;
        binding.cue_track = cue_track;
        binding.bind_type = bind_type;
        binding.updated_at = GetCurrentTimestamp();
        m_bindings[uri] = std::move(binding);
        m_modified = true;
    }

    // 同步将网易云歌曲 ID 写入已入库的本地曲目，方便后续歌词/封面和精确重匹配
    std::wstring platform, original_id;
    if (ParseOnlineUri(uri, platform, original_id) && platform == L"netease")
    {
        SongKey local_key(local_path, cue_track);
        if (CSongDataManager::GetInstance().IsItemExist(local_key))
        {
            SongInfo local_song = CSongDataManager::GetInstance().GetSongInfo(local_key);
            unsigned __int64 nid = _wcstoui64(original_id.c_str(), nullptr, 10);
            if (nid != 0 && local_song.song_id_netease != nid)
            {
                local_song.song_id_netease = nid;
                CSongDataManager::GetInstance().AddItem(local_song);
            }
        }
    }

    SaveIfModified();
}

bool COnlineTrackManager::RemoveBinding(const std::wstring& uri)
{
    bool removed = false;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_bindings.find(uri);
        if (it != m_bindings.end())
        {
            m_bindings.erase(it);
            m_modified = true;
            removed = true;
        }
    }
    if (removed)
        SaveIfModified();
    return removed;
}

void COnlineTrackManager::SetOnlineMeta(const std::wstring& uri, const OnlineTrackMeta& meta)
{
    if (!IsOnlinePlaceholderUri(uri))
        return;
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_online_meta[uri] = meta;
    m_modified = true;
}

bool COnlineTrackManager::GetOnlineMeta(const std::wstring& uri, OnlineTrackMeta& out) const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    auto it = m_online_meta.find(uri);
    if (it == m_online_meta.end())
        return false;
    out = it->second;
    return true;
}

std::wstring COnlineTrackManager::GetWebUrl(const std::wstring& uri) const
{
    OnlineTrackMeta meta;
    if (GetOnlineMeta(uri, meta) && !meta.web_url.empty())
        return meta.web_url;
    return GetDefaultWebUrl(uri);
}

std::wstring COnlineTrackManager::GetJumpUrl(const std::wstring& uri) const
{
    OnlineTrackMeta meta;
    if (GetOnlineMeta(uri, meta) && !meta.jump_url.empty())
        return meta.jump_url;
    return GetDefaultJumpUrl(uri);
}

std::unordered_map<std::wstring, OnlineTrackBinding> COnlineTrackManager::GetAllBindings() const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_bindings;
}

bool COnlineTrackManager::ResolveLocalSong(const SongInfo& song, SongInfo& resolved_out) const
{
    if (!IsOnlinePlaceholderUri(song.file_path))
    {
        resolved_out = song;
        return true;
    }

    OnlineTrackBinding binding;
    if (!GetBinding(song.file_path, binding) || !CCommon::FileExist(binding.local_path))
        return false;

    SongKey local_key(binding.local_path, binding.cue_track);
    SongInfo local_song;
    if (CSongDataManager::GetInstance().IsItemExist(local_key))
    {
        local_song = CSongDataManager::GetInstance().GetSongInfo(local_key);
    }
    else
    {
        local_song.file_path = binding.local_path;
        if (binding.cue_track > 0)
        {
            local_song.is_cue = true;
            local_song.track = binding.cue_track;
        }
    }

    // 若本地文件尚未填充标签，则用占位元数据兜底
    if (local_song.IsTitleEmpty() && !song.IsTitleEmpty())
        local_song.title = song.title;
    if (local_song.IsArtistEmpty() && !song.IsArtistEmpty())
        local_song.artist = song.artist;
    if (local_song.IsAlbumEmpty() && !song.IsAlbumEmpty())
        local_song.album = song.album;
    if (local_song.length().isZero() && !song.length().isZero())
        local_song.end_pos = song.length();

    std::wstring platform, original_id;
    if (local_song.song_id_netease == 0 && ParseOnlineUri(song.file_path, platform, original_id) && platform == L"netease")
    {
        local_song.song_id_netease = _wcstoui64(original_id.c_str(), nullptr, 10);
    }

    resolved_out = std::move(local_song);
    return true;
}

SongInfo COnlineTrackManager::ResolveForPlayback(const SongInfo& song) const
{
    SongInfo resolved;
    if (ResolveLocalSong(song, resolved))
        return resolved;
    return song;
}

std::wstring COnlineTrackManager::ResolveFilePath(const std::wstring& path) const
{
    if (!IsOnlinePlaceholderUri(path))
        return path;
    OnlineTrackBinding binding;
    if (GetBinding(path, binding) && CCommon::FileExist(binding.local_path))
        return binding.local_path;
    return path;
}

std::wstring COnlineTrackManager::NormalizeLocalPathForCompare(const std::wstring& path)
{
    std::wstring raw = path;
    while (!raw.empty() && (raw.back() == L' ' || raw.back() == L'\t'))
        raw.pop_back();
    std::wstring out;
    out.reserve(raw.size());
    bool is_unc = raw.size() >= 2 && (raw[0] == L'\\' || raw[0] == L'/') && (raw[1] == L'\\' || raw[1] == L'/');
    for (size_t i = 0; i < raw.size(); ++i)
    {
        wchar_t ch = raw[i];
        if (ch == L'/')
            ch = L'\\';
        else
            ch = static_cast<wchar_t>(towlower(ch));

        // 合并路径中多余的连续反斜杠（保留 UNC 路径开头的双反斜杠）
        if (ch == L'\\' && !out.empty() && out.back() == L'\\' && !(is_unc && out.size() == 1))
            continue;
        out.push_back(ch);
    }
    return out;
}

std::wstring COnlineTrackManager::MakeLocalTrackKey(const std::wstring& norm_path, int cue_track)
{
    return norm_path + L"|" + std::to_wstring(cue_track > 0 ? cue_track : 0);
}

bool COnlineTrackManager::GetBoundLocalKey(const std::wstring& uri, std::wstring& out_norm_path, int& out_cue_track) const
{
    out_norm_path.clear();
    out_cue_track = 0;
    if (!IsOnlinePlaceholderUri(uri))
        return false;
    OnlineTrackBinding binding;
    if (!GetBinding(uri, binding) || binding.local_path.empty())
        return false;
    out_norm_path = NormalizeLocalPathForCompare(binding.local_path);
    out_cue_track = binding.cue_track > 0 ? binding.cue_track : 0;
    return !out_norm_path.empty();
}

bool COnlineTrackManager::GetPlainLocalKey(const SongInfo& song, std::wstring& out_norm_path, int& out_cue_track)
{
    out_norm_path.clear();
    out_cue_track = 0;
    if (song.file_path.empty() || IsOnlinePlaceholderUri(song.file_path) || CCommon::IsURL(song.file_path))
        return false;
    out_norm_path = NormalizeLocalPathForCompare(song.file_path);
    out_cue_track = song.is_cue ? song.track : 0;
    return !out_norm_path.empty();
}

bool COnlineTrackManager::IsBoundPlaceholderMatchingLocal(const SongInfo& a, const SongInfo& b) const
{
    bool a_online = IsOnlinePlaceholderUri(a.file_path);
    bool b_online = IsOnlinePlaceholderUri(b.file_path);
    if (a_online == b_online)
        return false;

    const SongInfo& online_song = a_online ? a : b;
    const SongInfo& local_song = a_online ? b : a;

    std::wstring bound_path, local_path;
    int bound_cue = 0, local_cue = 0;
    if (!GetBoundLocalKey(online_song.file_path, bound_path, bound_cue))
        return false;
    if (!GetPlainLocalKey(local_song, local_path, local_cue))
        return false;
    return bound_path == local_path && bound_cue == local_cue;
}

int COnlineTrackManager::DeduplicateBoundLocalSongs(std::vector<SongInfo>& songs, int* cur_index) const
{
    if (songs.size() < 2)
        return 0;

    // 收集列表中所有已绑定占位曲目指向的本地音频 key -> 占位曲目在原列表中的位置
    std::unordered_map<std::wstring, int> bound_local_to_old_idx;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i)
    {
        std::wstring bound_path;
        int bound_cue = 0;
        if (GetBoundLocalKey(songs[i].file_path, bound_path, bound_cue))
        {
            std::wstring key = MakeLocalTrackKey(bound_path, bound_cue);
            if (bound_local_to_old_idx.find(key) == bound_local_to_old_idx.end())
                bound_local_to_old_idx[key] = i;
        }
    }

    if (bound_local_to_old_idx.empty())
        return 0;

    int old_cur = (cur_index != nullptr) ? *cur_index : -1;
    int redirected_old_cur = old_cur;
    std::vector<SongInfo> filtered;
    filtered.reserve(songs.size());
    std::vector<int> old_to_new(songs.size(), -1);
    int removed = 0;

    for (int i = 0; i < static_cast<int>(songs.size()); ++i)
    {
        std::wstring local_path;
        int local_cue = 0;
        if (GetPlainLocalKey(songs[i], local_path, local_cue))
        {
            auto it = bound_local_to_old_idx.find(MakeLocalTrackKey(local_path, local_cue));
            if (it != bound_local_to_old_idx.end())
            {
                if (i == old_cur)
                    redirected_old_cur = it->second;
                ++removed;
                continue;
            }
        }
        old_to_new[i] = static_cast<int>(filtered.size());
        filtered.push_back(std::move(songs[i]));
    }

    // 无论 removed 是否大于 0，都必须把已 move 到 filtered 的元素写回 songs，避免原向量残留 moved-from 空对象
    songs = std::move(filtered);
    if (removed > 0 && cur_index != nullptr)
    {
        if (redirected_old_cur >= 0 && redirected_old_cur < static_cast<int>(old_to_new.size()) && old_to_new[redirected_old_cur] >= 0)
            *cur_index = old_to_new[redirected_old_cur];
        else if (*cur_index >= static_cast<int>(songs.size()))
            *cur_index = songs.empty() ? 0 : static_cast<int>(songs.size()) - 1;
    }
    return removed;
}

bool COnlineTrackManager::FindLatestBoundUriForLocalKey(const std::wstring& norm_path, int cue_track, std::wstring& out_uri) const
{
    out_uri.clear();
    if (norm_path.empty())
        return false;

    int target_cue = cue_track > 0 ? cue_track : 0;
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    bool found = false;
    std::int64_t best_time = -1;
    std::wstring best_uri;

    for (const auto& kv : m_bindings)
    {
        const auto& b = kv.second;
        if (b.local_path.empty())
            continue;
        int b_cue = b.cue_track > 0 ? b.cue_track : 0;
        if (b_cue != target_cue)
            continue;
        if (NormalizeLocalPathForCompare(b.local_path) != norm_path)
            continue;

        if (!found || b.updated_at > best_time || (b.updated_at == best_time && kv.first > best_uri))
        {
            found = true;
            best_time = b.updated_at;
            best_uri = kv.first;
        }
    }

    if (found)
        out_uri = best_uri;
    return found;
}

bool COnlineTrackManager::FindLatestBoundUriForLocalSong(const SongInfo& song, std::wstring& out_uri) const
{
    std::wstring norm_path;
    int cue_track = 0;
    if (!GetPlainLocalKey(song, norm_path, cue_track))
        return false;
    return FindLatestBoundUriForLocalKey(norm_path, cue_track, out_uri);
}

SongInfo COnlineTrackManager::MakePlaceholderSongForUri(const std::wstring& uri) const
{
    SongInfo song;
    song.file_path = uri;
    EnrichSongInfo(song);
    return song;
}

SongInfo COnlineTrackManager::BuildLocalSongFromBinding(const OnlineTrackBinding& binding) const
{
    SongInfo song;
    if (binding.local_path.empty())
        return song;
    song.file_path = binding.local_path;
    if (binding.cue_track > 0)
    {
        song.is_cue = true;
        song.track = binding.cue_track;
    }
    SongInfo from_lib = CSongDataManager::GetInstance().GetSongInfo3(song);
    if (!from_lib.file_path.empty())
        return from_lib;
    return song;
}

int COnlineTrackManager::UpgradeBoundLocalSongsInList(std::vector<SongInfo>& songs, int* cur_index) const
{
    if (songs.empty())
        return 0;

    // 1. 快照本地音频 key -> 最近绑定的云端 URI
    struct BestBind { std::wstring uri; std::int64_t updated_at{}; };
    std::unordered_map<std::wstring, BestBind> local_to_uri;
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        if (m_bindings.empty())
            return 0;
        local_to_uri.reserve(m_bindings.size());
        for (const auto& kv : m_bindings)
        {
            if (kv.second.local_path.empty())
                continue;
            std::wstring key = MakeLocalTrackKey(
                NormalizeLocalPathForCompare(kv.second.local_path),
                kv.second.cue_track > 0 ? kv.second.cue_track : 0);
            auto it = local_to_uri.find(key);
            if (it == local_to_uri.end()
                || kv.second.updated_at > it->second.updated_at
                || (kv.second.updated_at == it->second.updated_at && kv.first > it->second.uri))
            {
                local_to_uri[key] = { kv.first, kv.second.updated_at };
            }
        }
    }

    if (local_to_uri.empty())
        return 0;

    // 2. 预扫描列表中原本已存在的云端 URI 及其位置，避免原地升级产生重复云端条目
    std::unordered_map<std::wstring, int> existing_uri_to_old_idx;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i)
    {
        if (IsOnlinePlaceholderUri(songs[i].file_path))
        {
            if (existing_uri_to_old_idx.find(songs[i].file_path) == existing_uri_to_old_idx.end())
                existing_uri_to_old_idx[songs[i].file_path] = i;
        }
    }

    int old_cur = (cur_index != nullptr) ? *cur_index : -1;
    int redirected_old_cur = old_cur;
    std::vector<SongInfo> result;
    result.reserve(songs.size());
    std::vector<int> old_to_new(songs.size(), -1);
    std::unordered_map<std::wstring, int> upgraded_uri_to_old_idx;
    int changed = 0;

    for (int i = 0; i < static_cast<int>(songs.size()); ++i)
    {
        std::wstring local_path;
        int local_cue = 0;
        if (GetPlainLocalKey(songs[i], local_path, local_cue))
        {
            auto it = local_to_uri.find(MakeLocalTrackKey(local_path, local_cue));
            if (it != local_to_uri.end())
            {
                const std::wstring& target_uri = it->second.uri;
                auto existing_it = existing_uri_to_old_idx.find(target_uri);
                if (existing_it != existing_uri_to_old_idx.end())
                {
                    // 列表中原本已有该云端条目，直接去重并把当前索引重定向到云端条目
                    if (i == old_cur)
                        redirected_old_cur = existing_it->second;
                    ++changed;
                    continue;
                }
                auto up_it = upgraded_uri_to_old_idx.find(target_uri);
                if (up_it != upgraded_uri_to_old_idx.end())
                {
                    // 列表中稍早位置已有另一份同文件升级后的云端条目，去重
                    if (i == old_cur)
                        redirected_old_cur = up_it->second;
                    ++changed;
                    continue;
                }
                upgraded_uri_to_old_idx[target_uri] = i;
                old_to_new[i] = static_cast<int>(result.size());
                result.push_back(MakePlaceholderSongForUri(target_uri));
                ++changed;
                continue;
            }
        }
        old_to_new[i] = static_cast<int>(result.size());
        result.push_back(std::move(songs[i]));
    }

    // 无论 changed 是否大于 0，都必须把已 move 到 result 的元素写回 songs，避免原向量残留 moved-from 空对象
    songs = std::move(result);
    if (changed > 0 && cur_index != nullptr)
    {
        if (redirected_old_cur >= 0 && redirected_old_cur < static_cast<int>(old_to_new.size()) && old_to_new[redirected_old_cur] >= 0)
            *cur_index = old_to_new[redirected_old_cur];
        else if (*cur_index >= static_cast<int>(songs.size()))
            *cur_index = songs.empty() ? 0 : static_cast<int>(songs.size()) - 1;
    }
    return changed;
}

int COnlineTrackManager::SplitUnboundUriInList(std::vector<SongInfo>& songs, const std::wstring& uri, const SongInfo& old_local_song, int* cur_index) const
{
    if (songs.empty() || !IsOnlinePlaceholderUri(uri))
        return 0;

    std::wstring old_norm_path;
    int old_cue = 0;
    if (!GetPlainLocalKey(old_local_song, old_norm_path, old_cue))
        return 0;
    std::wstring target_local_key = MakeLocalTrackKey(old_norm_path, old_cue);

    int uri_pos = -1;
    bool already_has_local = false;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i)
    {
        if (uri_pos < 0 && songs[i].file_path == uri)
            uri_pos = i;
        std::wstring lp;
        int lc = 0;
        if (GetPlainLocalKey(songs[i], lp, lc) && MakeLocalTrackKey(lp, lc) == target_local_key)
            already_has_local = true;
    }

    if (uri_pos < 0 || already_has_local)
        return 0;

    songs.insert(songs.begin() + uri_pos + 1, old_local_song);
    if (cur_index != nullptr && *cur_index > uri_pos)
        (*cur_index)++;
    return 1;
}

void COnlineTrackManager::EnrichSongInfo(SongInfo& song) const
{
    if (!IsOnlinePlaceholderUri(song.file_path))
        return;

    // 保持占位条目的 SongKey 为 (uri, 0)，不覆盖 file_path 和 is_cue
    OnlineTrackMeta meta;
    if (GetOnlineMeta(song.file_path, meta))
    {
        if (song.title.empty() && !meta.title.empty())
            song.title = meta.title;
        if (song.artist.empty() && !meta.artist.empty())
            song.artist = meta.artist;
        if (song.album.empty() && !meta.album.empty())
            song.album = meta.album;
        if (song.length().isZero() && meta.duration_ms > 0)
        {
            song.start_pos.fromInt(0);
            song.end_pos.fromInt(meta.duration_ms);
        }
    }

    std::wstring platform, original_id;
    if (ParseOnlineUri(song.file_path, platform, original_id) && platform == L"netease")
    {
        unsigned __int64 nid = _wcstoui64(original_id.c_str(), nullptr, 10);
        if (nid != 0)
            song.song_id_netease = nid;
    }

    // 若已绑定本地有效文件，补充音频技术信息与统计（仅内存展示，不改变虚拟 URI）
    SongInfo local_song;
    if (ResolveLocalSong(song, local_song))
    {
        song.bitrate = local_song.bitrate;
        song.freq = local_song.freq;
        song.bits = local_song.bits;
        song.channels = local_song.channels;
        song.listen_time = local_song.listen_time;
        song.last_played_time = local_song.last_played_time;
        song.rating = local_song.rating;
        song.lyric_file = local_song.lyric_file;
        if (song.length().isZero() && !local_song.length().isZero())
        {
            song.start_pos.fromInt(0);
            song.end_pos = local_song.length();
        }
    }
    else
    {
        song.bitrate = 0;
        song.freq = 0;
        song.bits = 0;
        song.channels = 0;
    }
}

void COnlineTrackManager::EnrichPlaylistSongs(std::vector<SongInfo>& songs) const
{
    for (auto& song : songs)
    {
        if (IsOnlinePlaceholderUri(song.file_path))
        {
            EnrichSongInfo(song);
        }
    }
}

void COnlineTrackManager::OpenInBrowser(const std::wstring& uri) const
{
    std::wstring url = GetWebUrl(uri);
    if (!url.empty())
    {
        ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOW);
    }
}

void COnlineTrackManager::OpenInClientApp(const std::wstring& uri) const
{
    std::wstring url = GetJumpUrl(uri);
    if (!url.empty())
    {
        ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOW);
    }
}
