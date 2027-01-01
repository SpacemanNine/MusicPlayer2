#include "stdafx.h"
#include "Playlist.h"
#include "Common.h"
#include "FilePathHelper.h"
#include "SongDataManager.h"
#include "OnlineTrackManager.h"
#include "TinyXml2Helper.h"
#include <unordered_map>
#include <unordered_set>

const vector<wstring> CPlaylistFile::m_surpported_playlist{ PLAYLIST_EXTENSION_2, L"m3u", L"m3u8", L"wpl", L"ttpl"};

/*
播放列表文件格式说明
每行一个曲目，每一行的格式为：
文件路径|是否为cue音轨|cue音轨起始时间|cue音轨结束时间|标题|艺术家|唱片集|曲目序号|比特率|流派|年份|注释|cue文件路径
播放列表至少要保存能够在song_data.dat清空时原样恢复特定歌曲的项目
目前除了cue音轨外，其他曲目只保存文件路径
列表cue条目必要保存的项目有“文件路径”、“音轨号”、“cue文件路径”，但出于向后兼容考虑仍然保留其他项目（实际上不以这些项目为准，外部编辑会被忽略）
*/

CPlaylistFile::CPlaylistFile()
{
}


CPlaylistFile::~CPlaylistFile()
{
}

wstring DeleteInvalidCh(const wstring& str)
{
    wstring result = str;
    CCommon::StringCharacterReplace(result, L'|', L'_');
    return result;
}

void CPlaylistFile::LoadFromFile(const wstring & file_path)
{
    m_path = file_path;

    //判断文件编码
    bool utf8{};
    wstring file_extension = CFilePathHelper(file_path).GetFileExtension();
    utf8 = (file_extension != L"m3u");

    std::string file_content;
    if (CCommon::GetFileContent(file_path.c_str(), file_content))
    {
        if (file_extension == L"wpl")
        {
            ParseWplFile(file_content);
        }
        else if (file_extension == L"ttpl")
        {
            ParseTtplFile(file_content);
        }
        else
        {
            std::wstring file_content_wcs = CCommon::StrToUnicode(file_content, utf8 ? CodeType::UTF8 : CodeType::ANSI);
            if (file_extension == L"m3u" || file_extension == L"m3u8")
                ParseM3uFile(file_content_wcs);
            else
                ParsePlaylistFile(file_content_wcs);
        }
    }
}

void CPlaylistFile::SaveToFile(const wstring& file_path, Type type) const
{
    SavePlaylistToFile(m_playlist, file_path, type);
}

void CPlaylistFile::SavePlaylistToFile(const vector<SongInfo>& song_list, const wstring& file_path, Type type)
{
    ofstream stream{ file_path };
    if (!stream.is_open())
        return;
    if (type == PL_PLAYLIST)
    {
        for (const auto& item : song_list)
        {
            if (item.file_path.empty()) continue;   // 不保存没有音频路径的项目
            stream << CCommon::UnicodeToStr(item.file_path, CodeType::UTF8_NO_BOM);
            bool is_online_placeholder = COnlineTrackManager::IsOnlinePlaceholderUri(item.file_path);
            if (item.is_cue || CCommon::IsURL(item.file_path) || is_online_placeholder)
            {
                // 出于向后兼容考虑必要这行代码，当song_list来自LoadFromFile加载的不记录cue_file_path的播放列表时item需要从媒体库加载cue_file_path
                SongInfo song = is_online_placeholder ? item : CSongDataManager::GetInstance().GetSongInfo3(item);
                //如果从媒体库中查询到的曲目的标签信息是空的，则使用原始的标签信息
                if (song.IsTagEmpty())
                    song.CopyAudioTag(item);
                if (is_online_placeholder)
                    COnlineTrackManager::GetInstance().EnrichSongInfo(song);
                CString buff;
                buff.Format(L"|%d|%d|%d|%s|%s|%s|%d|%d|%s|%s|%s|%s", song.is_cue, song.start_pos.toInt(), song.end_pos.toInt(),
                    DeleteInvalidCh(song.title).c_str(), DeleteInvalidCh(song.artist).c_str(), DeleteInvalidCh(song.album).c_str(),
                    song.track, song.bitrate,
                    DeleteInvalidCh(song.genre).c_str(), DeleteInvalidCh(song.get_year()).c_str(), DeleteInvalidCh(song.comment).c_str(),
                    song.cue_file_path.c_str()
                );
                stream << CCommon::UnicodeToStr(buff.GetString(), CodeType::UTF8_NO_BOM);
            }
            stream << "\n"; // 使用std::endl会触发flush影响效率
        }
    }
    else if (type == PL_M3U || type == PL_M3U8)
    {
        CodeType code_type{ CodeType::ANSI };
        if (type == PL_M3U8)
            code_type = CodeType::UTF8_NO_BOM;

        stream << "#EXTM3U" << '\n';
        std::set<std::wstring> saved_cue_path;      //已经保存过的cue文件的路径
        for (const auto& item : song_list)
        {
            if (item.file_path.empty()) continue;   // 不保存没有音频路径的项目
            SongInfo source_item = item;
            if (COnlineTrackManager::IsOnlinePlaceholderUri(item.file_path))
            {
                SongInfo resolved;
                if (!COnlineTrackManager::GetInstance().ResolveLocalSong(item, resolved) || resolved.file_path.empty())
                    continue;   // 未关联本地文件的占位曲目无法导出到 M3U/M3U8，直接跳过
                source_item = std::move(resolved);
            }
            // song_list可能来自LoadFromFile含有信息不足，此处先从媒体库载入最新数据，媒体库不存在的话会原样返回item
            SongInfo song = CSongDataManager::GetInstance().GetSongInfo3(source_item);
            //如果从媒体库中查询到的曲目的标签信息是空的，则使用原始的标签信息
            if (song.IsTagEmpty())
                song.CopyAudioTag(source_item);
            if (song.is_cue)
            {
                //如果播放列表中的项目是cue，且该cue文件没有保存过，则将其保存
                if (!song.cue_file_path.empty() && saved_cue_path.find(song.cue_file_path) == saved_cue_path.end())
                {
                    stream << "#" << '\n';
                    stream << CCommon::UnicodeToStr(song.cue_file_path, code_type) << '\n';
                    saved_cue_path.insert(song.cue_file_path);
                }
            }
            else
            {
                CString buff;
                buff.Format(_T("#EXTINF:%d,%s - %s"), song.length().toInt() / 1000, song.GetArtist().c_str(), song.GetTitle().c_str());
                stream << CCommon::UnicodeToStr(buff.GetString(), code_type) << '\n';
                stream << CCommon::UnicodeToStr(song.file_path, code_type) << '\n';
            }
        }
    }
    stream.close();
}

const vector<SongInfo>& CPlaylistFile::GetPlaylist() const
{
    return m_playlist;
}

int CPlaylistFile::AddSongsToPlaylist(const vector<SongInfo>& songs, bool insert_begin)
{
    auto& online_mgr = COnlineTrackManager::GetInstance();

    // 预索引当前列表，避免批量添加整个文件夹时出现 O(N*M) 卡顿
    std::unordered_set<std::wstring> exact_keys;
    std::unordered_set<std::wstring> bound_local_keys;
    std::unordered_map<std::wstring, size_t> plain_local_key_to_idx;

    auto make_exact_key = [](const SongInfo& s) -> std::wstring {
        std::wstring path_norm = COnlineTrackManager::IsOnlinePlaceholderUri(s.file_path)
            ? s.file_path
            : COnlineTrackManager::NormalizeLocalPathForCompare(s.file_path);
        return path_norm + L"|" + (s.is_cue ? L"1|" : L"0|") + std::to_wstring(s.is_cue ? s.track : 0);
    };

    exact_keys.reserve(m_playlist.size() + songs.size());
    for (size_t i = 0; i < m_playlist.size(); ++i)
    {
        const auto& existing = m_playlist[i];
        exact_keys.insert(make_exact_key(existing));

        std::wstring norm_path;
        int cue_track = 0;
        if (online_mgr.GetBoundLocalKey(existing.file_path, norm_path, cue_track))
        {
            bound_local_keys.insert(COnlineTrackManager::MakeLocalTrackKey(norm_path, cue_track));
        }
        else if (COnlineTrackManager::GetPlainLocalKey(existing, norm_path, cue_track))
        {
            std::wstring lk = COnlineTrackManager::MakeLocalTrackKey(norm_path, cue_track);
            if (plain_local_key_to_idx.find(lk) == plain_local_key_to_idx.end())
                plain_local_key_to_idx[lk] = i;
        }
    }

    int appended{};
    int upgraded{};
    for (const auto& orig_file : songs)
    {
        SongInfo file = orig_file;
        std::wstring auto_uri;
        if (online_mgr.FindLatestBoundUriForLocalSong(file, auto_uri))
        {
            file = online_mgr.MakePlaceholderSongForUri(auto_uri);
        }

        std::wstring ek = make_exact_key(file);
        if (exact_keys.count(ek) > 0)
            continue;

        std::wstring norm_path;
        int cue_track = 0;
        if (COnlineTrackManager::GetPlainLocalKey(file, norm_path, cue_track))
        {
            std::wstring lk = COnlineTrackManager::MakeLocalTrackKey(norm_path, cue_track);
            // 若该本地音频已被列表中某个云端占位曲目绑定，则跳过，避免重复
            if (bound_local_keys.count(lk) > 0)
                continue;
            exact_keys.insert(ek);
            plain_local_key_to_idx[lk] = m_playlist.size();
            m_playlist.push_back(file);
            ++appended;
        }
        else if (online_mgr.GetBoundLocalKey(file.file_path, norm_path, cue_track))
        {
            std::wstring lk = COnlineTrackManager::MakeLocalTrackKey(norm_path, cue_track);
            auto plain_it = plain_local_key_to_idx.find(lk);
            if (plain_it != plain_local_key_to_idx.end())
            {
                // 列表中已有对应的普通本地曲目，原地升级为云端占位曲目并保留其绑定
                size_t idx = plain_it->second;
                exact_keys.erase(make_exact_key(m_playlist[idx]));
                m_playlist[idx] = file;
                exact_keys.insert(ek);
                plain_local_key_to_idx.erase(plain_it);
                bound_local_keys.insert(lk);
                ++upgraded;
            }
            else
            {
                exact_keys.insert(ek);
                bound_local_keys.insert(lk);
                m_playlist.push_back(file);
                ++appended;
            }
        }
        else
        {
            exact_keys.insert(ek);
            m_playlist.push_back(file);
            ++appended;
        }
    }
    if (insert_begin && appended > 0)   // 使用循环旋转将新增条目移动到开头而不是直接插入到开头，可对参数songs去重
        std::rotate(m_playlist.rbegin(), m_playlist.rbegin() + appended, m_playlist.rend());
    return appended + upgraded;
}

void CPlaylistFile::MoveToSongList(vector<SongInfo>& song_list)
{
    song_list = std::move(m_playlist);
}

bool CPlaylistFile::IsSongInPlaylist(const SongInfo& song)
{
    return GetSongIndexInPlaylist(song) != -1;
}

int CPlaylistFile::GetSongIndexInPlaylist(const SongInfo& song)
{
    auto iter = std::find(m_playlist.begin(), m_playlist.end(), song);
    if (iter != m_playlist.end())
        return iter - m_playlist.begin();
    else
        return -1;
}

void CPlaylistFile::RemoveSong(const SongInfo& song)
{
    std::erase(m_playlist, song);
}

bool CPlaylistFile::IsPlaylistFile(const wstring& file_path)
{
    wstring file_extension = CFilePathHelper(file_path).GetFileExtension();
    return CCommon::IsItemInVector(m_surpported_playlist, file_extension);
}

bool CPlaylistFile::IsPlaylistExt(wstring ext)
{
    if (ext.empty())
        return false;
    if (ext.front() == L'.')
        ext =  ext.substr(1);
    return CCommon::IsItemInVector(m_surpported_playlist, ext);
}

void CPlaylistFile::ParsePlaylistFile(const std::wstring& file_contents)
{
    std::vector<std::wstring> lines;
    CCommon::StringSplitLine(file_contents, lines);
    for (wstring current_line : lines)
    {
        //去掉引号
        if (!current_line.empty() && current_line.front() == L'\"')
            current_line = current_line.substr(1);
        if (!current_line.empty() && current_line.back() == L'\"')
            current_line.pop_back();

        if (current_line.size() > 3)
        {
            SongInfo item;
            size_t index = current_line.find(L'|');
            item.file_path = current_line.substr(0, index);

            //是否为URL或在线占位URI
            bool is_url = CCommon::IsURL(item.file_path);
            bool is_online = COnlineTrackManager::IsOnlinePlaceholderUri(item.file_path);
            //如果是相对路径，则转换成绝对路径
            if (!is_url && !is_online)
                item.file_path = CCommon::RelativePathToAbsolutePath(item.file_path, CFilePathHelper(m_path).GetDir());

            if (index < current_line.size() - 1)
            {
                vector<wstring> result;
                CCommon::StringSplit(current_line, L'|', result, false);
                if (result.size() >= 2)
                    item.is_cue = (_wtoi(result[1].c_str()) != 0);
                if (result.size() >= 3)
                    item.start_pos.fromInt(_wtoi(result[2].c_str()));
                if (result.size() >= 4)
                    item.end_pos.fromInt(_wtoi(result[3].c_str()));
                //item.lengh = item.end_pos - item.start_pos;
                if (result.size() >= 5)
                    item.title = result[4];
                if (result.size() >= 6)
                    item.artist = result[5];
                if (result.size() >= 7)
                    item.album = result[6];
                if (result.size() >= 8)
                    item.track = _wtoi(result[7].c_str());
                if (result.size() >= 9)
                    item.bitrate = _wtoi(result[8].c_str());
                if (result.size() >= 10)
                    item.genre = result[9];
                if (result.size() >= 11)
                    item.SetYear(result[10].c_str());
                if (result.size() >= 12)
                    item.comment = result[11];
                if (result.size() >= 13)
                    item.cue_file_path = result[12];
            }
            if (is_url || is_online || CCommon::IsPath(item.file_path)) // 绝对路径的语法检查
            {
                m_playlist.push_back(item);
            }
        }
    }
}

void CPlaylistFile::ParseM3uFile(const std::wstring& file_contents)
{
    std::vector<std::wstring> lines;
    CCommon::StringSplitLine(file_contents, lines);
    std::wstring track_name;
    for (const wstring& current_line : lines)
    {
        if (current_line.substr(0, 7) == L"#EXTM3U")
            continue;

        //解析 #EXTINF 行获取曲目名称
        if (current_line.substr(0, 7) == L"#EXTINF")
        {
            size_t index = current_line.rfind(L',');
            if (index == std::wstring::npos)
                track_name.clear();
            else
                track_name = current_line.substr(index + 1);
        }
        //不是 #EXTINF 行
        else
        {
            SongInfo item;
            item.file_path = current_line;
            item.title = track_name;

            bool is_url = CCommon::IsURL(item.file_path);
            bool is_online = COnlineTrackManager::IsOnlinePlaceholderUri(item.file_path);
            //如果是相对路径，则转换成绝对路径
            if (!is_url && !is_online)
                item.file_path = CCommon::RelativePathToAbsolutePath(item.file_path, CFilePathHelper(m_path).GetDir());
            //绝对路径的语法检查
            if (is_url || is_online || CCommon::IsPath(item.file_path))
                m_playlist.push_back(item);

            track_name.clear();
        }
    }
}

void CPlaylistFile::ParseWplFile(const std::string& file_contents)
{
    tinyxml2::XMLDocument doc;
    doc.Parse(file_contents.c_str(), file_contents.size());
    auto* root = doc.RootElement();
    if (root != nullptr)
    {
        for (tinyxml2::XMLElement* child = root->FirstChildElement(); child != nullptr; child = child->NextSiblingElement())
        {
            std::string name = CTinyXml2Helper::ElementName(child);
            if (name == "body")
            {
                tinyxml2::XMLElement* seq_element = child->FirstChildElement();
                if (seq_element != nullptr)
                {
                    for (tinyxml2::XMLElement* media_element = seq_element->FirstChildElement(); media_element != nullptr; media_element = media_element->NextSiblingElement())
                    {
                        std::wstring file_path = CCommon::StrToUnicode(CTinyXml2Helper::ElementAttribute(media_element, "src"), CodeType::UTF8);
                        bool is_url = CCommon::IsURL(file_path);
                        //如果是相对路径，则转换成绝对路径
                        if (!is_url)
                            file_path = CCommon::RelativePathToAbsolutePath(file_path, CFilePathHelper(m_path).GetDir());
                        //绝对路径的语法检查
                        if (is_url || CCommon::IsPath(file_path))
                        {
                            SongInfo item;
                            item.file_path = file_path;
                            m_playlist.push_back(item);
                        }
                    }
                }
            }
        }
    }
}

void CPlaylistFile::ParseTtplFile(const std::string& file_contents)
{
    tinyxml2::XMLDocument doc;
    doc.Parse(file_contents.c_str(), file_contents.size());
    auto* root = doc.RootElement();
    if (root != nullptr)
    {
        for (tinyxml2::XMLElement* child = root->FirstChildElement(); child != nullptr; child = child->NextSiblingElement())
        {
            std::string name = CTinyXml2Helper::ElementName(child);
            if (name == "items")
            {
                for (tinyxml2::XMLElement* item_element = child->FirstChildElement(); item_element != nullptr; item_element = item_element->NextSiblingElement())
                {
                    name = CTinyXml2Helper::ElementName(item_element);
                    if (name == "item")
                    {
                        std::wstring file_path = CCommon::StrToUnicode(CTinyXml2Helper::ElementAttribute(item_element, "file"), CodeType::UTF8);
                        std::wstring title = CCommon::StrToUnicode(CTinyXml2Helper::ElementAttribute(item_element, "title"), CodeType::UTF8);
                        bool is_url = CCommon::IsURL(file_path);
                        //如果是相对路径，则转换成绝对路径
                        if (!is_url)
                            file_path = CCommon::RelativePathToAbsolutePath(file_path, CFilePathHelper(m_path).GetDir());
                        //绝对路径的语法检查
                        if (is_url || CCommon::IsPath(file_path))
                        {
                            SongInfo item;
                            item.file_path = file_path;
                            item.title = title;
                            m_playlist.push_back(item);
                        }
                    }
                }
            }
        }
    }
}
