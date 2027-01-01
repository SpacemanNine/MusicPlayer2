#include "stdafx.h"
#include "OnlinePlaylistSync.h"
#include "Common.h"
#include "FilePathHelper.h"
#include "MusicPlayer2.h"
#include "Playlist.h"
#include "CRecentList.h"
#include "Player.h"
#include "MusicPlayerCmdHelper.h"
#include "nlohmann/json.hpp"
#include <chrono>
#include <thread>
#include <unordered_set>

using json = nlohmann::json;

namespace
{
    std::string JsonGetString(const json& obj, const char* key, const std::string& def = "")
    {
        if (!obj.is_object() || !obj.contains(key))
            return def;
        const auto& val = obj[key];
        if (val.is_string())
            return val.get<std::string>();
        if (val.is_number_integer())
            return std::to_string(val.get<std::int64_t>());
        if (val.is_number_unsigned())
            return std::to_string(val.get<std::uint64_t>());
        return def;
    }

    std::int64_t JsonGetInt64(const json& obj, const char* key, std::int64_t def = 0)
    {
        if (!obj.is_object() || !obj.contains(key))
            return def;
        const auto& val = obj[key];
        if (val.is_number_integer())
            return val.get<std::int64_t>();
        if (val.is_number_unsigned())
            return static_cast<std::int64_t>(val.get<std::uint64_t>());
        if (val.is_string())
        {
            try { return std::stoll(val.get<std::string>()); }
            catch (...) { return def; }
        }
        return def;
    }

    int JsonGetInt(const json& obj, const char* key, int def = 0)
    {
        return static_cast<int>(JsonGetInt64(obj, key, def));
    }

    bool JsonGetBool(const json& obj, const char* key, bool def = false)
    {
        if (!obj.is_object() || !obj.contains(key))
            return def;
        const auto& val = obj[key];
        if (val.is_boolean())
            return val.get<bool>();
        if (val.is_number_integer())
            return val.get<std::int64_t>() != 0;
        return def;
    }

    // 从可能带有前置日志行的 CLI 输出中定位 JSON 起始位置
    std::string ExtractJsonPayload(const std::string& raw)
    {
        size_t pos_obj = raw.find('{');
        size_t pos_arr = raw.find('[');
        size_t start = std::string::npos;
        if (pos_obj != std::string::npos && pos_arr != std::string::npos)
            start = (std::min)(pos_obj, pos_arr);
        else if (pos_obj != std::string::npos)
            start = pos_obj;
        else
            start = pos_arr;
        if (start == std::string::npos)
            return raw;
        return raw.substr(start);
    }

    bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); ++i)
        {
            if (towlower(a[i]) != towlower(b[i]))
                return false;
        }
        return true;
    }

    SongInfo MakePlaceholderSongFromMeta(const OnlineTrackMeta& meta, const std::wstring& platform)
    {
        SongInfo song;
        std::wstring p = meta.platform.empty() ? platform : meta.platform;
        song.file_path = COnlineTrackManager::MakeOnlineUri(p, meta.original_id);
        song.title = meta.title;
        song.artist = meta.artist;
        song.album = meta.album;
        song.start_pos.fromInt(0);
        song.end_pos.fromInt(meta.duration_ms > 0 ? meta.duration_ms : 0);
        song.is_cue = false;
        song.track = 0;
        if (EqualsNoCase(p, L"netease") && !meta.original_id.empty())
        {
            song.song_id_netease = _wcstoui64(meta.original_id.c_str(), nullptr, 10);
        }
        return song;
    }
}

CNcmCliSyncProvider::CNcmCliSyncProvider(std::wstring cli_path)
    : m_cli_path(cli_path.empty() ? L"ncm-cli" : std::move(cli_path))
{
}

bool CNcmCliSyncProvider::RunCommandCaptureUtf8(
    const std::wstring& cli_path,
    const std::wstring& args,
    std::string& stdout_utf8,
    std::string& stderr_utf8,
    DWORD& exit_code,
    std::wstring& err_msg)
{
    stdout_utf8.clear();
    stderr_utf8.clear();
    exit_code = 0;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE hOutRead = nullptr, hOutWrite = nullptr;
    HANDLE hErrRead = nullptr, hErrWrite = nullptr;
    if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 0))
    {
        err_msg = L"Failed to create stdout pipe.";
        return false;
    }
    if (!CreatePipe(&hErrRead, &hErrWrite, &sa, 0))
    {
        CloseHandle(hOutRead);
        CloseHandle(hOutWrite);
        err_msg = L"Failed to create stderr pipe.";
        return false;
    }

    SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(hErrRead, HANDLE_FLAG_INHERIT, 0);

    // 通过 cmd.exe /d /s /c 调用以兼容 npm 全局安装的 ncm-cli.cmd 批处理包装器，并强制 UTF-8 代码页
    std::wstring cmd_line = L"cmd.exe /d /s /c \"chcp 65001 >nul && \"" + cli_path + L"\" " + args + L"\"";
    std::vector<wchar_t> cmd_buf(cmd_line.begin(), cmd_line.end());
    cmd_buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hOutWrite;
    si.hStdError = hErrWrite;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
        nullptr,
        cmd_buf.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    CloseHandle(hOutWrite);
    CloseHandle(hErrWrite);

    if (!ok)
    {
        DWORD win_err = GetLastError();
        CloseHandle(hOutRead);
        CloseHandle(hErrRead);
        err_msg = L"Failed to launch ncm-cli (Win32 error " + std::to_wstring(win_err) + L").";
        return false;
    }

    // 异步读取 stderr，防止管道缓冲区满导致死锁
    std::thread err_thread([hErrRead, &stderr_utf8]() {
        char buf[4096];
        DWORD read_bytes = 0;
        while (ReadFile(hErrRead, buf, sizeof(buf), &read_bytes, nullptr) && read_bytes > 0)
        {
            stderr_utf8.append(buf, read_bytes);
        }
    });

    char out_buf[4096];
    DWORD out_read = 0;
    while (ReadFile(hOutRead, out_buf, sizeof(out_buf), &out_read, nullptr) && out_read > 0)
    {
        stdout_utf8.append(out_buf, out_read);
    }

    if (err_thread.joinable())
        err_thread.join();

    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &exit_code);

    CloseHandle(hOutRead);
    CloseHandle(hErrRead);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    if (exit_code != 0 && stdout_utf8.empty())
    {
        std::wstring err_w = CCommon::StrToUnicode(stderr_utf8, CodeType::UTF8);
        err_msg = L"ncm-cli exited with code " + std::to_wstring(exit_code);
        if (!err_w.empty())
            err_msg += L": " + err_w;
        return false;
    }
    return true;
}

bool CNcmCliSyncProvider::ParseNcmPlaylistListJson(
    const std::string& json_utf8,
    bool is_collected,
    std::vector<OnlinePlaylistInfo>& out_list,
    int& out_record_count,
    std::wstring& err_msg)
{
    out_record_count = 0;
    try
    {
        json root = json::parse(ExtractJsonPayload(json_utf8));
        int code = JsonGetInt(root, "code", -1);
        if (code != 200)
        {
            std::string msg = JsonGetString(root, "message", "API error");
            err_msg = L"ncm-cli returned code " + std::to_wstring(code) + L": " + CCommon::StrToUnicode(msg, CodeType::UTF8);
            return false;
        }
        if (!root.contains("data") || !root["data"].is_object())
        {
            err_msg = L"Unexpected ncm-cli playlist JSON: missing data object.";
            return false;
        }
        const auto& data = root["data"];
        out_record_count = JsonGetInt(data, "recordCount", 0);
        if (!data.contains("records") || !data["records"].is_array())
            return true;

        for (const auto& rec : data["records"])
        {
            if (!rec.is_object())
                continue;
            OnlinePlaylistInfo info;
            info.platform = L"netease";
            info.provider = L"ncm-cli";
            info.original_id = CCommon::StrToUnicode(JsonGetString(rec, "originalId"), CodeType::UTF8);
            info.encrypted_id = CCommon::StrToUnicode(JsonGetString(rec, "id"), CodeType::UTF8);
            info.name = CCommon::StrToUnicode(JsonGetString(rec, "name"), CodeType::UTF8);
            info.cover_url = CCommon::StrToUnicode(JsonGetString(rec, "coverImgUrl"), CodeType::UTF8);
            info.jump_url = CCommon::StrToUnicode(JsonGetString(rec, "jumpUrl"), CodeType::UTF8);
            info.track_count = JsonGetInt(rec, "trackCount", 0);
            info.special_type = JsonGetInt(rec, "specialType", 0);
            info.subscribed = is_collected || JsonGetBool(rec, "subed", false);
            if (!info.encrypted_id.empty() && !info.original_id.empty())
            {
                out_list.push_back(std::move(info));
            }
        }
        return true;
    }
    catch (const std::exception& e)
    {
        err_msg = L"Failed to parse ncm-cli playlist JSON: " + CCommon::StrToUnicode(e.what(), CodeType::UTF8);
        return false;
    }
}

bool CNcmCliSyncProvider::ParseNcmPlaylistTracksJson(
    const std::string& json_utf8,
    std::vector<OnlineTrackMeta>& out_tracks,
    std::wstring& err_msg)
{
    try
    {
        json root = json::parse(ExtractJsonPayload(json_utf8));
        int code = JsonGetInt(root, "code", -1);
        if (code != 200)
        {
            std::string msg = JsonGetString(root, "message", "API error");
            err_msg = L"ncm-cli returned code " + std::to_wstring(code) + L": " + CCommon::StrToUnicode(msg, CodeType::UTF8);
            return false;
        }
        if (!root.contains("data") || !root["data"].is_array())
        {
            err_msg = L"Unexpected ncm-cli tracks JSON: missing data array.";
            return false;
        }

        for (const auto& item : root["data"])
        {
            if (!item.is_object())
                continue;
            OnlineTrackMeta meta;
            meta.platform = L"netease";
            meta.original_id = CCommon::StrToUnicode(JsonGetString(item, "originalId"), CodeType::UTF8);
            meta.encrypted_id = CCommon::StrToUnicode(JsonGetString(item, "id"), CodeType::UTF8);
            meta.title = CCommon::StrToUnicode(JsonGetString(item, "name"), CodeType::UTF8);
            meta.duration_ms = JsonGetInt(item, "duration", 0);
            meta.cover_url = CCommon::StrToUnicode(JsonGetString(item, "coverImgUrl"), CodeType::UTF8);
            meta.jump_url = CCommon::StrToUnicode(JsonGetString(item, "jumpUrl"), CodeType::UTF8);
            meta.visible = JsonGetBool(item, "visible", true);

            if (!meta.original_id.empty())
            {
                meta.web_url = L"https://music.163.com/#/song?id=" + meta.original_id;
                if (meta.jump_url.empty())
                    meta.jump_url = L"orpheus://song/" + meta.original_id;
            }

            if (item.contains("album") && item["album"].is_object())
            {
                meta.album = CCommon::StrToUnicode(JsonGetString(item["album"], "name"), CodeType::UTF8);
            }

            const json* artists_arr = nullptr;
            if (item.contains("artists") && item["artists"].is_array() && !item["artists"].empty())
                artists_arr = &item["artists"];
            else if (item.contains("fullArtists") && item["fullArtists"].is_array() && !item["fullArtists"].empty())
                artists_arr = &item["fullArtists"];

            if (artists_arr != nullptr)
            {
                std::wstring joined;
                for (const auto& artist_obj : *artists_arr)
                {
                    if (!artist_obj.is_object())
                        continue;
                    std::wstring name = CCommon::StrToUnicode(JsonGetString(artist_obj, "name"), CodeType::UTF8);
                    if (name.empty())
                        continue;
                    if (!joined.empty())
                        joined += L'/';
                    joined += name;
                }
                meta.artist = std::move(joined);
            }

            if (!meta.original_id.empty())
            {
                out_tracks.push_back(std::move(meta));
            }
        }
        return true;
    }
    catch (const std::exception& e)
    {
        err_msg = L"Failed to parse ncm-cli tracks JSON: " + CCommon::StrToUnicode(e.what(), CodeType::UTF8);
        return false;
    }
}

bool CNcmCliSyncProvider::FetchPlaylistsBySubcmd(
    const std::wstring& subcmd,
    bool is_collected,
    std::vector<OnlinePlaylistInfo>& out_list,
    std::wstring& err_msg)
{
    const int page_limit = 500;
    int offset = 0;
    for (int page = 0; page < 10; ++page)
    {
        std::wstring args = L"playlist " + subcmd + L" --limit " + std::to_wstring(page_limit)
            + L" --offset " + std::to_wstring(offset) + L" --output json";
        std::string stdout_utf8, stderr_utf8;
        DWORD exit_code = 0;
        if (!RunCommandCaptureUtf8(m_cli_path, args, stdout_utf8, stderr_utf8, exit_code, err_msg))
            return false;

        size_t before = out_list.size();
        int record_count = 0;
        if (!ParseNcmPlaylistListJson(stdout_utf8, is_collected, out_list, record_count, err_msg))
            return false;

        size_t got = out_list.size() - before;
        offset += static_cast<int>(got);
        if (got == 0 || static_cast<int>(got) < page_limit || (record_count > 0 && offset >= record_count))
            break;
    }
    return true;
}

bool CNcmCliSyncProvider::FetchPlaylists(
    std::vector<OnlinePlaylistInfo>& out_list,
    std::wstring& err_msg,
    OnlineSyncProgressCallback progress_cb)
{
    out_list.clear();
    if (progress_cb)
        progress_cb(theApp.m_str_table.LoadText(L"MSG_ONLINE_FETCHING_PLAYLISTS"));

    if (!FetchPlaylistsBySubcmd(L"created", false, out_list, err_msg))
        return false;

    // 收藏歌单拉取失败时不阻断已创建的歌单，但仍尝试合并
    std::wstring collected_err;
    std::vector<OnlinePlaylistInfo> collected;
    if (FetchPlaylistsBySubcmd(L"collected", true, collected, collected_err))
    {
        std::unordered_set<std::wstring> seen_ids;
        for (const auto& p : out_list)
            seen_ids.insert(p.original_id);
        for (auto& p : collected)
        {
            if (seen_ids.insert(p.original_id).second)
                out_list.push_back(std::move(p));
        }
    }
    return true;
}

bool CNcmCliSyncProvider::FetchPlaylistTracks(
    const OnlinePlaylistInfo& playlist,
    std::vector<OnlineTrackMeta>& out_tracks,
    std::wstring& err_msg,
    OnlineSyncProgressCallback progress_cb)
{
    OnlineSyncDetailedCallback detail_cb;
    if (progress_cb)
    {
        detail_cb = [progress_cb](const OnlineSyncProgressEvent& ev) {
            if (!ev.stage_text.empty())
                progress_cb(ev.stage_text);
        };
    }
    return FetchPlaylistTracksDetailed(playlist, out_tracks, err_msg, detail_cb, nullptr);
}

bool CNcmCliSyncProvider::FetchPlaylistTracksDetailed(
    const OnlinePlaylistInfo& playlist,
    std::vector<OnlineTrackMeta>& out_tracks,
    std::wstring& err_msg,
    OnlineSyncDetailedCallback detail_cb,
    const std::atomic<bool>* cancel_flag)
{
    out_tracks.clear();
    if (playlist.encrypted_id.empty())
    {
        err_msg = L"Playlist encrypted_id is empty.";
        return false;
    }

    auto emit = [&](int percent, const std::wstring& stage, const std::wstring& log = L"") {
        if (detail_cb)
        {
            OnlineSyncProgressEvent ev;
            ev.percent = percent;
            ev.stage_text = stage;
            ev.log_line = log;
            detail_cb(ev);
        }
    };

    const int page_limit = 100;
    int offset = 0;
    for (int page = 0; page < 100; ++page)
    {
        if (cancel_flag != nullptr && cancel_flag->load())
        {
            err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
            return false;
        }

        int pct = 10;
        if (playlist.track_count > 0)
            pct = 10 + (std::min)(65, static_cast<int>((out_tracks.size() * 65) / static_cast<size_t>(playlist.track_count)));
        else
            pct = 10 + (std::min)(60, page * 12);

        std::wstring stage;
        if (playlist.track_count > 0)
        {
            stage = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_FETCH_PAGE_KNOWN",
                { playlist.name, page + 1, out_tracks.size(), playlist.track_count });
        }
        else
        {
            stage = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_FETCH_PAGE",
                { playlist.name, page + 1, out_tracks.size() });
        }
        std::wstring log = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_REQ_PAGE",
            { page + 1, offset, page_limit });
        emit(pct, stage, log);

        std::wstring args = L"playlist tracks --playlistId " + playlist.encrypted_id
            + L" --limit " + std::to_wstring(page_limit)
            + L" --offset " + std::to_wstring(offset)
            + L" --output json";
        std::string stdout_utf8, stderr_utf8;
        DWORD exit_code = 0;
        if (!RunCommandCaptureUtf8(m_cli_path, args, stdout_utf8, stderr_utf8, exit_code, err_msg))
            return false;

        if (cancel_flag != nullptr && cancel_flag->load())
        {
            err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
            return false;
        }

        std::vector<OnlineTrackMeta> batch;
        if (!ParseNcmPlaylistTracksJson(stdout_utf8, batch, err_msg))
            return false;

        if (batch.empty())
            break;

        for (auto& t : batch)
            out_tracks.push_back(std::move(t));

        offset += static_cast<int>(batch.size());
        int after_pct = 10;
        if (playlist.track_count > 0)
            after_pct = 10 + (std::min)(65, static_cast<int>((out_tracks.size() * 65) / static_cast<size_t>(playlist.track_count)));
        else
            after_pct = 10 + (std::min)(65, (page + 1) * 12);

        std::wstring page_done_log = theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_PAGE_OK",
            { page + 1, batch.size(), out_tracks.size() });
        emit(after_pct, stage, page_done_log);

        if (static_cast<int>(batch.size()) < page_limit)
            break;
        if (playlist.track_count > 0 && offset >= playlist.track_count)
            break;
    }
    return true;
}

//////////////////////////////////////////////////////////////////////////
// COnlinePlaylistSyncMgr
//////////////////////////////////////////////////////////////////////////

COnlinePlaylistSyncMgr& COnlinePlaylistSyncMgr::GetInstance()
{
    static COnlinePlaylistSyncMgr instance;
    return instance;
}

std::int64_t COnlinePlaylistSyncMgr::GetCurrentTimestamp()
{
    auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}

std::wstring COnlinePlaylistSyncMgr::SanitizePlaylistFileName(const std::wstring& name)
{
    std::wstring out = name;
    const std::wstring invalid_chars = L"\\/:*?\"<>|";
    for (wchar_t& ch : out)
    {
        if (invalid_chars.find(ch) != std::wstring::npos || ch < 32)
            ch = L'_';
    }
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.'))
        out.pop_back();
    while (!out.empty() && out.front() == L' ')
        out.erase(out.begin());
    if (out.empty())
        out = L"online_playlist";
    return out;
}

void COnlinePlaylistSyncMgr::Load(const std::wstring& config_path)
{
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_config_path = config_path;
    m_synced_playlists.clear();
    m_ncm_cli_path = L"ncm-cli";

    std::string content;
    if (!CCommon::GetFileContent(config_path.c_str(), content) || content.empty())
        return;

    try
    {
        json root = json::parse(content);
        std::string cli = JsonGetString(root, "ncm_cli_path", "ncm-cli");
        if (!cli.empty())
            m_ncm_cli_path = CCommon::StrToUnicode(cli, CodeType::UTF8);

        if (root.contains("playlists") && root["playlists"].is_array())
        {
            for (const auto& item : root["playlists"])
            {
                if (!item.is_object())
                    continue;
                SyncedPlaylistConfig cfg;
                cfg.local_playlist_path = CCommon::StrToUnicode(JsonGetString(item, "local_playlist_path"), CodeType::UTF8);
                cfg.provider = CCommon::StrToUnicode(JsonGetString(item, "provider", "ncm-cli"), CodeType::UTF8);
                cfg.platform = CCommon::StrToUnicode(JsonGetString(item, "platform", "netease"), CodeType::UTF8);
                cfg.encrypted_id = CCommon::StrToUnicode(JsonGetString(item, "encrypted_id"), CodeType::UTF8);
                cfg.original_id = CCommon::StrToUnicode(JsonGetString(item, "original_id"), CodeType::UTF8);
                cfg.name = CCommon::StrToUnicode(JsonGetString(item, "name"), CodeType::UTF8);
                cfg.source_path = CCommon::StrToUnicode(JsonGetString(item, "source_path"), CodeType::UTF8);
                cfg.special_type = JsonGetInt(item, "special_type", 0);
                cfg.last_track_count = JsonGetInt(item, "last_track_count", 0);
                cfg.last_sync_time = JsonGetInt64(item, "last_sync_time", 0);
                if (!cfg.local_playlist_path.empty())
                    m_synced_playlists.push_back(std::move(cfg));
            }
        }
    }
    catch (const std::exception&)
    {
        // Ignore malformed config file
    }
}

void COnlinePlaylistSyncMgr::Save(const std::wstring& config_path)
{
    std::wstring target = config_path.empty() ? m_config_path : config_path;
    if (target.empty())
        return;

    json root;
    root["version"] = 1;
    root["playlists"] = json::array();

    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        root["ncm_cli_path"] = CCommon::UnicodeToStr(m_ncm_cli_path, CodeType::UTF8_NO_BOM);
        for (const auto& cfg : m_synced_playlists)
        {
            root["playlists"].push_back({
                { "local_playlist_path", CCommon::UnicodeToStr(cfg.local_playlist_path, CodeType::UTF8_NO_BOM) },
                { "provider", CCommon::UnicodeToStr(cfg.provider, CodeType::UTF8_NO_BOM) },
                { "platform", CCommon::UnicodeToStr(cfg.platform, CodeType::UTF8_NO_BOM) },
                { "encrypted_id", CCommon::UnicodeToStr(cfg.encrypted_id, CodeType::UTF8_NO_BOM) },
                { "original_id", CCommon::UnicodeToStr(cfg.original_id, CodeType::UTF8_NO_BOM) },
                { "name", CCommon::UnicodeToStr(cfg.name, CodeType::UTF8_NO_BOM) },
                { "source_path", CCommon::UnicodeToStr(cfg.source_path, CodeType::UTF8_NO_BOM) },
                { "special_type", cfg.special_type },
                { "last_track_count", cfg.last_track_count },
                { "last_sync_time", cfg.last_sync_time }
            });
        }
    }

    std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
    if (ofs.is_open())
    {
        std::string dumped = root.dump(2);
        ofs.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        ofs.close();
    }
}

std::wstring COnlinePlaylistSyncMgr::GetNcmCliPath() const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_ncm_cli_path;
}

void COnlinePlaylistSyncMgr::SetNcmCliPath(const std::wstring& cli_path)
{
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        m_ncm_cli_path = cli_path.empty() ? L"ncm-cli" : cli_path;
    }
    Save();
}

std::vector<SyncedPlaylistConfig> COnlinePlaylistSyncMgr::GetSyncedPlaylists() const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_synced_playlists;
}

std::wstring COnlinePlaylistSyncMgr::ResolveLocalPlaylistPath(const SyncedPlaylistConfig& cfg) const
{
    if (CCommon::IsPath(cfg.local_playlist_path))
        return cfg.local_playlist_path;
    return theApp.m_playlist_dir + cfg.local_playlist_path;
}

bool COnlinePlaylistSyncMgr::FindSyncedPlaylistByLocalPath(const std::wstring& local_playlist_path, SyncedPlaylistConfig& out_cfg) const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    for (const auto& cfg : m_synced_playlists)
    {
        if (EqualsNoCase(ResolveLocalPlaylistPath(cfg), local_playlist_path) || EqualsNoCase(cfg.local_playlist_path, local_playlist_path))
        {
            out_cfg = cfg;
            return true;
        }
    }
    return false;
}

bool COnlinePlaylistSyncMgr::FindSyncedPlaylistByRemoteId(const std::wstring& platform, const std::wstring& original_id, SyncedPlaylistConfig& out_cfg) const
{
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    for (const auto& cfg : m_synced_playlists)
    {
        if (EqualsNoCase(cfg.platform, platform) && cfg.original_id == original_id && !original_id.empty())
        {
            out_cfg = cfg;
            return true;
        }
    }
    return false;
}

bool COnlinePlaylistSyncMgr::IsSyncedPlaylist(const std::wstring& local_playlist_path) const
{
    SyncedPlaylistConfig dummy;
    return FindSyncedPlaylistByLocalPath(local_playlist_path, dummy);
}

bool COnlinePlaylistSyncMgr::RenameSyncedPlaylist(const std::wstring& old_local_path, const std::wstring& new_local_path)
{
    if (old_local_path.empty() || new_local_path.empty())
        return false;
    bool changed = false;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        for (auto& cfg : m_synced_playlists)
        {
            if (EqualsNoCase(ResolveLocalPlaylistPath(cfg), old_local_path) || EqualsNoCase(cfg.local_playlist_path, old_local_path))
            {
                cfg.local_playlist_path = new_local_path;
                changed = true;
            }
        }
    }
    if (changed)
        Save();
    return changed;
}

void COnlinePlaylistSyncMgr::UpsertSyncedConfig(const SyncedPlaylistConfig& cfg)
{
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        bool updated = false;
        for (auto& item : m_synced_playlists)
        {
            bool same_remote = !cfg.original_id.empty() && EqualsNoCase(item.platform, cfg.platform) && item.original_id == cfg.original_id;
            bool same_local = EqualsNoCase(item.local_playlist_path, cfg.local_playlist_path);
            if (same_remote || same_local)
            {
                item = cfg;
                updated = true;
                break;
            }
        }
        if (!updated)
            m_synced_playlists.push_back(cfg);
    }
    Save();
}

bool COnlinePlaylistSyncMgr::ParseStandardPlaylistJson(
    const std::string& json_utf8,
    std::wstring& out_playlist_name,
    std::wstring& out_platform,
    std::vector<OnlineTrackMeta>& out_tracks,
    std::wstring& err_msg)
{
    out_tracks.clear();
    out_playlist_name.clear();
    out_platform = L"netease";

    try
    {
        json root = json::parse(ExtractJsonPayload(json_utf8));

        // 兼容直接导出保存的 ncm-cli playlist tracks 原始输出
        if (root.is_object() && root.contains("code") && root.contains("data") && root["data"].is_array())
        {
            out_platform = L"netease";
            return CNcmCliSyncProvider::ParseNcmPlaylistTracksJson(json_utf8, out_tracks, err_msg);
        }

        const json* arr = nullptr;
        if (root.is_array())
        {
            arr = &root;
        }
        else if (root.is_object())
        {
            out_playlist_name = CCommon::StrToUnicode(JsonGetString(root, "name"), CodeType::UTF8);
            std::string plat = JsonGetString(root, "platform", "netease");
            if (!plat.empty())
                out_platform = CCommon::StrToUnicode(plat, CodeType::UTF8);
            if (root.contains("tracks") && root["tracks"].is_array())
                arr = &root["tracks"];
            else if (root.contains("songs") && root["songs"].is_array())
                arr = &root["songs"];
        }

        if (arr == nullptr)
        {
            err_msg = L"JSON file must contain a 'tracks' array or be a valid ncm-cli tracks JSON.";
            return false;
        }

        for (const auto& item : *arr)
        {
            if (!item.is_object())
                continue;
            OnlineTrackMeta meta;
            std::string item_plat = JsonGetString(item, "platform");
            meta.platform = item_plat.empty() ? out_platform : CCommon::StrToUnicode(item_plat, CodeType::UTF8);
            std::string oid = JsonGetString(item, "original_id");
            if (oid.empty())
                oid = JsonGetString(item, "originalId");
            if (oid.empty())
                oid = JsonGetString(item, "id");
            meta.original_id = CCommon::StrToUnicode(oid, CodeType::UTF8);
            meta.encrypted_id = CCommon::StrToUnicode(JsonGetString(item, "encrypted_id"), CodeType::UTF8);

            std::string title = JsonGetString(item, "title");
            if (title.empty())
                title = JsonGetString(item, "name");
            meta.title = CCommon::StrToUnicode(title, CodeType::UTF8);

            std::string artist = JsonGetString(item, "artist");
            if (artist.empty() && item.contains("artists") && item["artists"].is_array())
            {
                for (const auto& a : item["artists"])
                {
                    std::string aname = a.is_string() ? a.get<std::string>() : JsonGetString(a, "name");
                    if (!aname.empty())
                    {
                        if (!artist.empty())
                            artist += '/';
                        artist += aname;
                    }
                }
            }
            meta.artist = CCommon::StrToUnicode(artist, CodeType::UTF8);

            std::string album = JsonGetString(item, "album");
            if (album.empty() && item.contains("album") && item["album"].is_object())
                album = JsonGetString(item["album"], "name");
            meta.album = CCommon::StrToUnicode(album, CodeType::UTF8);

            meta.duration_ms = JsonGetInt(item, "duration_ms", 0);
            if (meta.duration_ms <= 0)
                meta.duration_ms = JsonGetInt(item, "duration", 0);

            meta.cover_url = CCommon::StrToUnicode(JsonGetString(item, "cover_url"), CodeType::UTF8);
            meta.web_url = CCommon::StrToUnicode(JsonGetString(item, "web_url"), CodeType::UTF8);
            meta.jump_url = CCommon::StrToUnicode(JsonGetString(item, "jump_url"), CodeType::UTF8);
            meta.visible = JsonGetBool(item, "visible", true);

            if (!meta.original_id.empty())
            {
                std::wstring uri = COnlineTrackManager::MakeOnlineUri(meta.platform, meta.original_id);
                if (meta.web_url.empty())
                    meta.web_url = COnlineTrackManager::GetDefaultWebUrl(uri);
                if (meta.jump_url.empty())
                    meta.jump_url = COnlineTrackManager::GetDefaultJumpUrl(uri);
                out_tracks.push_back(std::move(meta));
            }
        }
        return true;
    }
    catch (const std::exception& e)
    {
        err_msg = L"Failed to parse JSON file: " + CCommon::StrToUnicode(e.what(), CodeType::UTF8);
        return false;
    }
}

std::vector<SongInfo> COnlinePlaylistSyncMgr::MergeSyncedPlaylist(
    const std::vector<SongInfo>& existing_songs,
    const std::vector<OnlineTrackMeta>& remote_tracks,
    const std::wstring& platform,
    OnlineSyncMergeStats& stats)
{
    stats = OnlineSyncMergeStats{};
    stats.total_remote_count = static_cast<int>(remote_tracks.size());

    // 1. 统计当前已存在的该平台占位曲目（云端同步歌单采用纯云端镜像模式，旧的本地混入条目仅从列表移除，绝不删磁盘文件）
    std::unordered_set<std::wstring> existing_platform_uris;

    for (const auto& song : existing_songs)
    {
        if (song.file_path.empty())
            continue;
        std::wstring song_plat, song_oid;
        if (COnlineTrackManager::ParseOnlineUri(song.file_path, song_plat, song_oid) && EqualsNoCase(song_plat, platform))
        {
            existing_platform_uris.insert(song.file_path);
        }
    }

    // 2. 按云端最新顺序构建占位曲目（去重）
    std::vector<SongInfo> merged;
    merged.reserve(remote_tracks.size());
    std::unordered_set<std::wstring> remote_uris_seen;

    for (const auto& meta : remote_tracks)
    {
        std::wstring p = meta.platform.empty() ? platform : meta.platform;
        std::wstring uri = COnlineTrackManager::MakeOnlineUri(p, meta.original_id);
        if (uri.empty() || !remote_uris_seen.insert(uri).second)
            continue;

        if (existing_platform_uris.count(uri) > 0)
            stats.updated_count++;
        else
            stats.added_count++;

        SongInfo placeholder = MakePlaceholderSongFromMeta(meta, p);
        merged.push_back(std::move(placeholder));
    }

    // 3. 统计云端已删除的占位曲目数（仅从播放列表移除，不删本地文件和全局绑定）
    for (const auto& old_uri : existing_platform_uris)
    {
        if (remote_uris_seen.count(old_uri) == 0)
            stats.removed_placeholder_count++;
    }

    return merged;
}

bool COnlinePlaylistSyncMgr::FetchRemotePlaylists(
    std::vector<OnlinePlaylistInfo>& out_list,
    std::wstring& err_msg,
    OnlineSyncProgressCallback progress_cb)
{
    CNcmCliSyncProvider provider(GetNcmCliPath());
    return provider.FetchPlaylists(out_list, err_msg, progress_cb);
}

bool COnlinePlaylistSyncMgr::SyncPlaylist(
    const OnlinePlaylistInfo& remote_pl,
    std::wstring& out_local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg,
    OnlineSyncProgressCallback progress_cb)
{
    OnlineSyncDetailedCallback detail_cb;
    if (progress_cb)
    {
        detail_cb = [progress_cb](const OnlineSyncProgressEvent& ev) {
            if (!ev.stage_text.empty())
                progress_cb(ev.stage_text);
        };
    }
    return SyncPlaylistDetailed(remote_pl, out_local_playlist_path, out_stats, err_msg, detail_cb, nullptr);
}

bool COnlinePlaylistSyncMgr::SyncPlaylistDetailed(
    const OnlinePlaylistInfo& remote_pl,
    std::wstring& out_local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg,
    OnlineSyncDetailedCallback detail_cb,
    const std::atomic<bool>* cancel_flag)
{
    auto emit = [&](int percent, const std::wstring& stage, const std::wstring& log = L"") {
        if (detail_cb)
        {
            OnlineSyncProgressEvent ev;
            ev.percent = percent;
            ev.stage_text = stage;
            ev.log_line = log;
            detail_cb(ev);
        }
    };

    if (cancel_flag != nullptr && cancel_flag->load())
    {
        err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
        return false;
    }

    emit(5,
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_STAGE_CONNECT", { remote_pl.name }),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_START", { remote_pl.name, remote_pl.provider }));

    CNcmCliSyncProvider provider(GetNcmCliPath());
    std::vector<OnlineTrackMeta> remote_tracks;
    if (!provider.FetchPlaylistTracksDetailed(remote_pl, remote_tracks, err_msg, detail_cb, cancel_flag))
        return false;

    if (cancel_flag != nullptr && cancel_flag->load())
    {
        err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
        return false;
    }

    // 写入全局在线元数据缓存
    emit(80,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_META"),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_META", { remote_tracks.size() }));

    for (const auto& meta : remote_tracks)
    {
        std::wstring uri = COnlineTrackManager::MakeOnlineUri(meta.platform, meta.original_id);
        if (!uri.empty())
            COnlineTrackManager::GetInstance().SetOnlineMeta(uri, meta);
    }
    COnlineTrackManager::GetInstance().SaveIfModified();

    // 确定对应的本地 .playlist 路径（若之前同步过，则沿用已有路径）
    SyncedPlaylistConfig existing_cfg;
    std::wstring local_path;
    if (FindSyncedPlaylistByRemoteId(remote_pl.platform, remote_pl.original_id, existing_cfg))
    {
        local_path = ResolveLocalPlaylistPath(existing_cfg);
    }
    else
    {
        std::wstring base_name = SanitizePlaylistFileName(remote_pl.name);
        local_path = theApp.m_playlist_dir + base_name + PLAYLIST_EXTENSION;
        // 若同名文件已被另一个不同远程 ID 占用，附加 ID 避免覆盖
        SyncedPlaylistConfig conflict_cfg;
        if (FindSyncedPlaylistByLocalPath(local_path, conflict_cfg) && conflict_cfg.original_id != remote_pl.original_id)
        {
            local_path = theApp.m_playlist_dir + base_name + L"_" + remote_pl.original_id + PLAYLIST_EXTENSION;
        }
    }

    // 加载现有播放列表并与云端安全合并
    emit(88,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_MERGE"),
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_LOG_MERGE"));

    std::vector<SongInfo> existing_songs;
    if (CCommon::FileExist(local_path))
    {
        CPlaylistFile pl_file;
        pl_file.LoadFromFile(local_path);
        pl_file.MoveToSongList(existing_songs);
    }

    std::vector<SongInfo> merged = MergeSyncedPlaylist(existing_songs, remote_tracks, remote_pl.platform, out_stats);
    COnlineTrackManager::GetInstance().EnrichPlaylistSongs(merged);

    for (const auto& s : merged)
    {
        if (COnlineTrackManager::GetInstance().IsPlayablePlaceholder(s.file_path))
            out_stats.already_bound_count++;
    }

    if (cancel_flag != nullptr && cancel_flag->load())
    {
        err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
        return false;
    }

    // 注册到最近播放列表并写盘
    emit(95,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_SAVE"),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_SAVE", { merged.size() }));

    CRecentList::Instance().AddNewItem(ListItem{ LT_PLAYLIST, local_path });
    CPlaylistFile::SavePlaylistToFile(merged, local_path, CPlaylistFile::PL_PLAYLIST);

    // 保存同步配置
    SyncedPlaylistConfig new_cfg;
    new_cfg.local_playlist_path = local_path;
    new_cfg.provider = remote_pl.provider;
    new_cfg.platform = remote_pl.platform;
    new_cfg.encrypted_id = remote_pl.encrypted_id;
    new_cfg.original_id = remote_pl.original_id;
    new_cfg.name = remote_pl.name;
    new_cfg.special_type = remote_pl.special_type;
    new_cfg.last_track_count = static_cast<int>(remote_tracks.size());
    new_cfg.last_sync_time = GetCurrentTimestamp();
    UpsertSyncedConfig(new_cfg);

    out_local_playlist_path = local_path;
    emit(100, theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_DONE"), L"");
    return true;
}

bool COnlinePlaylistSyncMgr::RefreshSyncedPlaylist(
    const std::wstring& local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg,
    OnlineSyncProgressCallback progress_cb)
{
    OnlineSyncDetailedCallback detail_cb;
    if (progress_cb)
    {
        detail_cb = [progress_cb](const OnlineSyncProgressEvent& ev) {
            if (!ev.stage_text.empty())
                progress_cb(ev.stage_text);
        };
    }
    return RefreshSyncedPlaylistDetailed(local_playlist_path, out_stats, err_msg, detail_cb, nullptr);
}

bool COnlinePlaylistSyncMgr::RefreshSyncedPlaylistDetailed(
    const std::wstring& local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg,
    OnlineSyncDetailedCallback detail_cb,
    const std::atomic<bool>* cancel_flag)
{
    SyncedPlaylistConfig cfg;
    if (!FindSyncedPlaylistByLocalPath(local_playlist_path, cfg))
    {
        err_msg = L"Current playlist is not linked to an online synced playlist.";
        return false;
    }

    if (EqualsNoCase(cfg.provider, L"json"))
    {
        std::wstring out_path;
        return ImportFromJsonFileDetailed(cfg.source_path, out_path, out_stats, err_msg, detail_cb, cancel_flag);
    }

    OnlinePlaylistInfo info;
    info.platform = cfg.platform;
    info.provider = cfg.provider;
    info.encrypted_id = cfg.encrypted_id;
    info.original_id = cfg.original_id;
    info.name = cfg.name;
    info.special_type = cfg.special_type;
    info.track_count = cfg.last_track_count;

    std::wstring out_path;
    return SyncPlaylistDetailed(info, out_path, out_stats, err_msg, detail_cb, cancel_flag);
}

bool COnlinePlaylistSyncMgr::ImportFromJsonFile(
    const std::wstring& json_file_path,
    std::wstring& out_local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg)
{
    return ImportFromJsonFileDetailed(json_file_path, out_local_playlist_path, out_stats, err_msg, nullptr, nullptr);
}

bool COnlinePlaylistSyncMgr::ImportFromJsonFileDetailed(
    const std::wstring& json_file_path,
    std::wstring& out_local_playlist_path,
    OnlineSyncMergeStats& out_stats,
    std::wstring& err_msg,
    OnlineSyncDetailedCallback detail_cb,
    const std::atomic<bool>* cancel_flag)
{
    auto emit = [&](int percent, const std::wstring& stage, const std::wstring& log = L"") {
        if (detail_cb)
        {
            OnlineSyncProgressEvent ev;
            ev.percent = percent;
            ev.stage_text = stage;
            ev.log_line = log;
            detail_cb(ev);
        }
    };

    if (cancel_flag != nullptr && cancel_flag->load())
    {
        err_msg = theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_CANCELED");
        return false;
    }

    emit(15,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_READ_JSON"),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_READ_JSON", { json_file_path }));

    std::string content;
    if (!CCommon::GetFileContent(json_file_path.c_str(), content) || content.empty())
    {
        err_msg = L"Failed to read JSON file: " + json_file_path;
        return false;
    }

    std::wstring playlist_name, platform;
    std::vector<OnlineTrackMeta> remote_tracks;
    if (!ParseStandardPlaylistJson(content, playlist_name, platform, remote_tracks, err_msg))
        return false;

    if (playlist_name.empty())
    {
        CFilePathHelper helper(json_file_path);
        playlist_name = helper.GetFileNameWithoutExtension();
    }

    emit(60,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_META"),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_META", { remote_tracks.size() }));

    for (const auto& meta : remote_tracks)
    {
        std::wstring uri = COnlineTrackManager::MakeOnlineUri(meta.platform, meta.original_id);
        if (!uri.empty())
            COnlineTrackManager::GetInstance().SetOnlineMeta(uri, meta);
    }
    COnlineTrackManager::GetInstance().SaveIfModified();

    emit(80,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_MERGE"),
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_LOG_MERGE"));

    std::wstring local_path = theApp.m_playlist_dir + SanitizePlaylistFileName(playlist_name) + PLAYLIST_EXTENSION;
    std::vector<SongInfo> existing_songs;
    if (CCommon::FileExist(local_path))
    {
        CPlaylistFile pl_file;
        pl_file.LoadFromFile(local_path);
        pl_file.MoveToSongList(existing_songs);
    }

    std::vector<SongInfo> merged = MergeSyncedPlaylist(existing_songs, remote_tracks, platform, out_stats);
    COnlineTrackManager::GetInstance().EnrichPlaylistSongs(merged);

    for (const auto& s : merged)
    {
        if (COnlineTrackManager::GetInstance().IsPlayablePlaceholder(s.file_path))
            out_stats.already_bound_count++;
    }

    emit(95,
        theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_SAVE"),
        theApp.m_str_table.LoadTextFormat(L"MSG_ONLINE_REFRESH_LOG_SAVE", { merged.size() }));

    CRecentList::Instance().AddNewItem(ListItem{ LT_PLAYLIST, local_path });
    CPlaylistFile::SavePlaylistToFile(merged, local_path, CPlaylistFile::PL_PLAYLIST);

    SyncedPlaylistConfig cfg;
    cfg.local_playlist_path = local_path;
    cfg.provider = L"json";
    cfg.platform = platform;
    cfg.name = playlist_name;
    cfg.source_path = json_file_path;
    cfg.last_track_count = static_cast<int>(remote_tracks.size());
    cfg.last_sync_time = GetCurrentTimestamp();
    UpsertSyncedConfig(cfg);

    out_local_playlist_path = local_path;
    emit(100, theApp.m_str_table.LoadText(L"MSG_ONLINE_REFRESH_STAGE_DONE"), L"");
    return true;
}

void COnlinePlaylistSyncMgr::PropagateBindingChangesToLocalPlaylists(
    const std::vector<std::pair<std::wstring, SongInfo>>& splits_to_insert,
    bool run_upgrade)
{
    if (splits_to_insert.empty() && !run_upgrade)
        return;

    auto& online_mgr = COnlineTrackManager::GetInstance();
    bool cur_is_playlist = CPlayer::GetInstance().IsPlaylistMode();
    std::wstring cur_pl_norm = cur_is_playlist
        ? COnlineTrackManager::NormalizeLocalPathForCompare(CPlayer::GetInstance().GetPlaylistPath())
        : std::wstring();

    // 1. 扫描所有磁盘上的非同步 .playlist 文件（跳过当前正在播放的列表，它由 CPlayer 在内存中更新并保存）
    bool any_disk_playlist_changed = false;
    if (!theApp.m_playlist_dir.empty())
    {
        std::wstring pattern = theApp.m_playlist_dir + L"*" PLAYLIST_EXTENSION;
        WIN32_FIND_DATAW find_data{};
        HANDLE hFind = FindFirstFileW(pattern.c_str(), &find_data);
        if (hFind != INVALID_HANDLE_VALUE)
        {
            do
            {
                if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                    continue;
                std::wstring pl_path = theApp.m_playlist_dir + find_data.cFileName;
                if (IsSyncedPlaylist(pl_path))
                    continue;
                if (!cur_pl_norm.empty() && COnlineTrackManager::NormalizeLocalPathForCompare(pl_path) == cur_pl_norm)
                    continue;

                CPlaylistFile pl_file;
                pl_file.LoadFromFile(pl_path);
                std::vector<SongInfo> songs;
                pl_file.MoveToSongList(songs);
                if (songs.empty())
                    continue;

                int changed = 0;
                for (const auto& sp : splits_to_insert)
                {
                    changed += online_mgr.SplitUnboundUriInList(songs, sp.first, sp.second, nullptr);
                }
                if (run_upgrade)
                {
                    changed += online_mgr.UpgradeBoundLocalSongsInList(songs, nullptr);
                }
                if (changed > 0)
                {
                    CPlaylistFile::SavePlaylistToFile(songs, pl_path, CPlaylistFile::PL_PLAYLIST);
                    any_disk_playlist_changed = true;
                }
            } while (FindNextFileW(hFind, &find_data));
            FindClose(hFind);
        }
    }

    // 2. 更新当前正在播放的列表（非同步列表执行拆分/升级并写盘，同步列表仅刷新元数据）
    int cur_changed = CPlayer::GetInstance().ApplyOnlineBindingChangesToCurrentPlaylist(splits_to_insert, run_upgrade);

    if (any_disk_playlist_changed && cur_changed == 0)
    {
        CMusicPlayerCmdHelper::RefreshMediaTabData(CMusicPlayerCmdHelper::ML_PLAYLIST);
    }
}

