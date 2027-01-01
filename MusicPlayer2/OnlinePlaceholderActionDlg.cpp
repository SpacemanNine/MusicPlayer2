#include "stdafx.h"
#include "OnlinePlaceholderActionDlg.h"
#include "MusicPlayer2.h"
#include "OnlineTrackManager.h"

namespace
{
    std::vector<BYTE> BuildEmptyDialogTemplate(DWORD style, short cx_dlu, short cy_dlu)
    {
        std::vector<BYTE> buf(sizeof(DLGTEMPLATE) + sizeof(WORD) * 3, 0);
        DLGTEMPLATE* p = reinterpret_cast<DLGTEMPLATE*>(buf.data());
        p->style = style;
        p->dwExtendedStyle = 0;
        p->cdit = 0;
        p->x = 0;
        p->y = 0;
        p->cx = cx_dlu;
        p->cy = cy_dlu;
        return buf;
    }

    void CreateSystemUiFont(CFont& font)
    {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
        {
            font.CreateFontIndirectW(&ncm.lfMessageFont);
        }
        else
        {
            font.CreateStockObject(DEFAULT_GUI_FONT);
        }
    }
}

COnlinePlaceholderActionDlg::COnlinePlaceholderActionDlg(const SongInfo& song, CWnd* pParent)
    : m_song(song)
{
    m_dlg_template = BuildEmptyDialogTemplate(
        WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        240, 120);
    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_dlg_template.data()), pParent);
}

COnlinePlaceholderActionDlg::~COnlinePlaceholderActionDlg()
{
}

BEGIN_MESSAGE_MAP(COnlinePlaceholderActionDlg, CDialog)
    ON_BN_CLICKED(IDC_ONLINE_ACT_BIND_LOCAL, &COnlinePlaceholderActionDlg::OnBtnBindLocal)
    ON_BN_CLICKED(IDC_ONLINE_ACT_OPEN_WEB, &COnlinePlaceholderActionDlg::OnBtnOpenWeb)
    ON_BN_CLICKED(IDC_ONLINE_ACT_OPEN_CLIENT, &COnlinePlaceholderActionDlg::OnBtnOpenClient)
END_MESSAGE_MAP()

BOOL COnlinePlaceholderActionDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    CreateSystemUiFont(m_font);
    SetFont(&m_font);

    std::wstring dlg_title = theApp.m_str_table.LoadText(L"TITLE_ONLINE_PLACEHOLDER_ACTION");
    SetWindowTextW(dlg_title.c_str());

    const int margin = theApp.DPI(16);
    const int dlg_w = theApp.DPI(460);
    const int info_h = theApp.DPI(120);
    const int btn_h = theApp.DPI(30);
    const int btn_gap = theApp.DPI(8);
    const int btn_y = margin + info_h + theApp.DPI(12);
    const int dlg_h = btn_y + btn_h + margin;

    // 调整窗口总尺寸（含标题栏和边框）
    CRect rc(0, 0, dlg_w, dlg_h);
    AdjustWindowRectEx(&rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOMOVE);
    CenterWindow(GetParent());

    // 拼装提示文案
    std::wstring platform, original_id;
    COnlineTrackManager::ParseOnlineUri(m_song.file_path, platform, original_id);
    std::wstring info;
    info += theApp.m_str_table.LoadText(L"MSG_ONLINE_PLACEHOLDER_UNBOUND") + L"\r\n\r\n";
    info += theApp.m_str_table.LoadText(L"TXT_TITLE") + L": " + m_song.GetTitle() + L"\r\n";
    info += theApp.m_str_table.LoadText(L"TXT_ARTIST") + L": " + m_song.GetArtist() + L"\r\n";
    info += theApp.m_str_table.LoadText(L"TXT_ALBUM") + L": " + m_song.GetAlbum() + L"\r\n";
    info += theApp.m_str_table.LoadText(L"TXT_ONLINE_SOURCE") + L": "
        + COnlineTrackManager::GetPlatformDisplayName(platform) + L" (" + original_id + L")";

    m_info_static.Create(info.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
        CRect(margin, margin, dlg_w - margin, margin + info_h), this, IDC_ONLINE_ACT_INFO);
    m_info_static.SetFont(&m_font);

    std::wstring jump_url = COnlineTrackManager::GetInstance().GetJumpUrl(m_song.file_path);
    std::wstring web_url = COnlineTrackManager::GetInstance().GetWebUrl(m_song.file_path);

    int cur_x = margin;
    const int w_bind = theApp.DPI(122);
    const int w_web = theApp.DPI(112);
    const int w_client = theApp.DPI(112);
    const int w_cancel = dlg_w - margin * 2 - w_bind - w_web - w_client - btn_gap * 3;

    std::wstring txt_bind = theApp.m_str_table.LoadText(L"BTN_ONLINE_BIND_LOCAL");
    std::wstring txt_web = theApp.m_str_table.LoadText(L"BTN_ONLINE_OPEN_WEB");
    std::wstring txt_client = theApp.m_str_table.LoadText(L"BTN_ONLINE_OPEN_CLIENT");
    std::wstring txt_cancel = theApp.m_str_table.LoadText(L"TXT_CLOSE");

    m_btn_bind.Create(txt_bind.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        CRect(cur_x, btn_y, cur_x + w_bind, btn_y + btn_h), this, IDC_ONLINE_ACT_BIND_LOCAL);
    m_btn_bind.SetFont(&m_font);
    cur_x += w_bind + btn_gap;

    m_btn_web.Create(txt_web.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(cur_x, btn_y, cur_x + w_web, btn_y + btn_h), this, IDC_ONLINE_ACT_OPEN_WEB);
    m_btn_web.SetFont(&m_font);
    m_btn_web.EnableWindow(!web_url.empty());
    cur_x += w_web + btn_gap;

    m_btn_client.Create(txt_client.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(cur_x, btn_y, cur_x + w_client, btn_y + btn_h), this, IDC_ONLINE_ACT_OPEN_CLIENT);
    m_btn_client.SetFont(&m_font);
    m_btn_client.EnableWindow(!jump_url.empty());
    cur_x += w_client + btn_gap;

    m_btn_cancel.Create(txt_cancel.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(cur_x, btn_y, dlg_w - margin, btn_y + btn_h), this, IDCANCEL);
    m_btn_cancel.SetFont(&m_font);

    m_btn_bind.SetFocus();
    return FALSE;
}

void COnlinePlaceholderActionDlg::OnBtnBindLocal()
{
    m_action_result = ACT_BIND_LOCAL;
    EndDialog(IDOK);
}

void COnlinePlaceholderActionDlg::OnBtnOpenWeb()
{
    m_action_result = ACT_OPEN_WEB;
    EndDialog(IDOK);
}

void COnlinePlaceholderActionDlg::OnBtnOpenClient()
{
    m_action_result = ACT_OPEN_CLIENT;
    EndDialog(IDOK);
}
