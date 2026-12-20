#include "ProfileEditDialog.h"

#include "common/rdp/RustDeskTunnel.h"
#include "common/ui/ProfileEditBehavior.h"
#include "resources/resource.h"

#include <uxtheme.h>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

IMPLEMENT_DYNAMIC(ProfileEditDialog, CDialogEx)

BEGIN_MESSAGE_MAP(ProfileEditDialog, CDialogEx)
    ON_BN_CLICKED(IDC_PROFILE_MORE, OnMoreClicked)
    ON_BN_CLICKED(IDC_PROFILE_RD_TEST, OnRustDeskTestClicked)
    ON_MESSAGE(wmRustDeskTestDone, OnRustDeskTestDone)
END_MESSAGE_MAP()

ProfileEditDialog::ProfileEditDialog(CWnd *parent)
    : CDialogEx(IDD_PROFILE_DIALOG, parent)
{
}

ProfileEditDialog::~ProfileEditDialog() = default;

void ProfileEditDialog::DoDataExchange(CDataExchange *dx)
{
    CDialogEx::DoDataExchange(dx);
    DDX_Text(dx, IDC_PROFILE_NAME, m_name);
    DDX_Text(dx, IDC_PROFILE_HOST, m_address);
    DDX_Text(dx, IDC_PROFILE_EXTRA1, m_extra1);
    DDX_Text(dx, IDC_PROFILE_EXTRA2, m_extra2);
    DDX_Text(dx, IDC_PROFILE_USERNAME, m_username);
    DDX_Text(dx, IDC_PROFILE_PASSWORD, m_password);
    DDX_Text(dx, IDC_PROFILE_RD_ID, m_rdId);
    DDX_Text(dx, IDC_PROFILE_RD_PASSWORD, m_rdPassword);
    DDX_Control(dx, IDOK, m_btnOK);
    DDX_Control(dx, IDCANCEL, m_btnCancel);
    DDX_Control(dx, IDC_CARD_RDP, m_cardRdp);
    DDX_Control(dx, IDC_CARD_RUSTDESK, m_cardRustDesk);
}

BOOL ProfileEditDialog::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    EnableThemeDialogTexture(GetSafeHwnd(), ETDT_ENABLETAB);

    if (m_btnOK.GetSafeHwnd())
        m_btnOK.ModifyStyle(BS_DEFPUSHBUTTON, BS_OWNERDRAW);
    if (m_btnCancel.GetSafeHwnd())
        m_btnCancel.ModifyStyle(BS_DEFPUSHBUTTON, BS_OWNERDRAW);
    m_btnOK.setDefault(true);

    m_cardRdp.setCaption(L"RDP");
    m_cardRustDesk.setCaption(L"RustDesk");
    // Extra addresses are shown only once the user asked for them, or when
    // the profile already has some.
    applyMoreExpanded(m_moreExpanded);
    return TRUE;
}

void ProfileEditDialog::OnMoreClicked()
{
    UpdateData(TRUE);
    // Collapse keeps whatever was typed: the hint below the address line
    // keeps the extra addresses visible so nothing is silently dropped.
    applyMoreExpanded(!m_moreExpanded);
}

void ProfileEditDialog::applyMoreExpanded(bool expanded)
{
    m_moreExpanded = expanded;
    for (int id : { IDC_PROFILE_EXTRA1, IDC_PROFILE_EXTRA2 }) {
        if (CWnd *edit = GetDlgItem(id))
            edit->ShowWindow(expanded ? SW_SHOW : SW_HIDE);
    }

    // Collapsed: the hint under the address line lists what else will be
    // tried, so nothing typed earlier is silently out of sight.
    std::wstring joined;
    for (const CString *value : { &m_extra1, &m_extra2 }) {
        CString trimmed = *value;
        trimmed.Trim();
        if (trimmed.IsEmpty())
            continue;
        if (!joined.empty())
            joined += L", ";
        joined += static_cast<LPCWSTR>(trimmed);
    }
    if (CWnd *hint = GetDlgItem(IDC_PROFILE_EXTRA_HINT)) {
        hint->SetWindowText((L"Also tries: " + joined).c_str());
        hint->ShowWindow(!expanded && !joined.empty() ? SW_SHOW : SW_HIDE);
    }
    if (CWnd *more = GetDlgItem(IDC_PROFILE_MORE))
        more->SetWindowText(expanded ? L"- Less..." : L"+ More...");
}

void ProfileEditDialog::OnRustDeskTestClicked()
{
    UpdateData(TRUE);
    CString rdId = m_rdId;
    rdId.Trim();
    if (rdId.IsEmpty())
        return;
    if (CWnd *test = GetDlgItem(IDC_PROFILE_RD_TEST)) {
        test->EnableWindow(FALSE);
        test->SetWindowText(L"Testing...");
    }

    // The handshake can take up to its 15 s timeout; keep the dialog responsive.
    const std::wstring id(rdId), password(m_rdPassword);
    const HWND dialog = GetSafeHwnd();
    std::thread([dialog, id, password] {
        std::string error;
        int port = 0;
        {
            std::unique_ptr<rdp::RustDeskTunnel> tunnel = rdp::makeRustDeskTunnel();
            port = tunnel->open(rdp::RustDeskTunnelSpec{ id, password }, error);
            tunnel->close();
        }
        const std::wstring text = port > 0
            ? L"RustDesk tunnel OK."
            : L"RustDesk tunnel failed: " + std::wstring(error.begin(), error.end());
        ::PostMessage(dialog, wmRustDeskTestDone, static_cast<WPARAM>(port > 0), reinterpret_cast<LPARAM>(new std::wstring(text)));
    }).detach();
}

LRESULT ProfileEditDialog::OnRustDeskTestDone(WPARAM ok, LPARAM text)
{
    const std::unique_ptr<std::wstring> message(reinterpret_cast<std::wstring *>(text));
    if (CWnd *test = GetDlgItem(IDC_PROFILE_RD_TEST)) {
        test->EnableWindow(TRUE);
        test->SetWindowText(L"Test tunnel");
    }
    MessageBox(message->c_str(), L"RustDesk Tunnel", ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONWARNING);
    return 0;
}

void ProfileEditDialog::OnOK()
{
    UpdateData(TRUE);
    const ProfileEditValidationResult validation =
        validateProfileEditFields(static_cast<LPCWSTR>(m_name),
                                  static_cast<LPCWSTR>(m_address));
    if (validation == ProfileEditValidationResult::MissingRequiredField)
        return;

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        MessageBox(L"Connection name cannot contain ',' or '\"'.",
                   L"Invalid Connection Name",
                   MB_OK | MB_ICONWARNING);
        return;
    }

    CString error;
    if (!readAddressFields(m_profile, error)) {
        MessageBox(error, L"Invalid Address", MB_OK | MB_ICONWARNING);
        return;
    }

    CString rdId = m_rdId;
    rdId.Trim();
    if (!rdId.IsEmpty() && (rdId.GetLength() != 9 || rdId.SpanIncluding(L"0123456789") != 9)) {
        MessageBox(L"RustDesk ID must be 9 digits.", L"Invalid RustDesk ID", MB_OK | MB_ICONWARNING);
        return;
    }

    CDialogEx::OnOK();
}

bool ProfileEditDialog::readAddressFields(Profile &p, CString &error) const
{
    p.name = static_cast<LPCWSTR>(m_name);
    CString rdId = m_rdId;
    rdId.Trim();
    p.username = static_cast<LPCWSTR>(m_username);
    p.password = static_cast<LPCWSTR>(m_password);
    p.clipboardEnabled = true;   // no longer a UI option: always on
    p.ignoreCertificate = true;  // no longer a UI option: always on
    p.rustdeskId = static_cast<LPCWSTR>(rdId);
    p.rustdeskPassword = static_cast<LPCWSTR>(m_rdPassword);
    // Domain is not edited here; whatever the profile had stays in force (a
    // DOMAIN\\user username takes precedence inside FreeRDP).

    const ProfileAddress first = parseProfileAddress(static_cast<LPCWSTR>(m_address));
    if (first.host.empty()) {
        error.Format(L"\"%s\" is not a valid address. Use host or host:port.", static_cast<LPCWSTR>(m_address));
        return false;
    }
    p.host = first.host;
    p.port = first.port;
    // The dialog has room for two extras; a profile that carries more keeps
    // the rest, since those are not shown and so not edited here.
    std::vector<std::wstring> extras(m_profile.extraAddresses.begin() + std::min<std::size_t>(2, m_profile.extraAddresses.size()),
                                     m_profile.extraAddresses.end());
    std::vector<std::wstring> shown;
    for (const CString *v : { &m_extra1, &m_extra2 }) {
        CString s = *v;
        s.Trim();
        if (s.IsEmpty())
            continue;
        const ProfileAddress parsed = parseProfileAddress(static_cast<LPCWSTR>(s));
        if (parsed.host.empty()) {
            error.Format(L"\"%s\" is not a valid address. Use host or host:port.", static_cast<LPCWSTR>(s));
            return false;
        }
        shown.push_back(formatProfileAddress(parsed.host, parsed.port));
    }
    shown.insert(shown.end(), extras.begin(), extras.end());
    p.extraAddresses = std::move(shown);
    return true;
}

void ProfileEditDialog::setProfile(const Profile &profile)
{
    m_profile = profile;
    m_name = profile.name.c_str();
    m_address = formatProfileAddress(profile.host, profile.port).c_str();
    m_extra1 = profile.extraAddresses.size() > 0 ? profile.extraAddresses[0].c_str() : L"";
    m_extra2 = profile.extraAddresses.size() > 1 ? profile.extraAddresses[1].c_str() : L"";
    m_username = profile.username.c_str();
    m_password = profile.password.c_str();
    m_rdId = profile.rustdeskId.c_str();
    m_rdPassword = profile.rustdeskPassword.c_str();
    m_moreExpanded = !profile.extraAddresses.empty();
}

Profile ProfileEditDialog::profile() const
{
    Profile p = m_profile;
    CString error;
    readAddressFields(p, error);
    p.fullScreenOnConnect = m_profile.fullScreenOnConnect;
    return p;
}
