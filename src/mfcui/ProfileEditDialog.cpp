#include "ProfileEditDialog.h"

#include "common/rdp/RustDeskTunnel.h"
#include "common/ui/ProfileEditBehavior.h"
#include "resources/resource.h"

#include <uxtheme.h>
#include <memory>
#include <thread>
#include <vector>

namespace
{
bool isRustDeskId(const CString &text)
{
    CString trimmed = text;
    trimmed.Trim();
    return trimmed.GetLength() == 9 && trimmed.SpanIncluding(L"0123456789") == 9;
}
}

IMPLEMENT_DYNAMIC(ProfileEditDialog, CDialogEx)

BEGIN_MESSAGE_MAP(ProfileEditDialog, CDialogEx)
    ON_EN_CHANGE(IDC_PROFILE_RD_ID, OnRustDeskIdChanged)
    ON_BN_CLICKED(IDC_PROFILE_PASSWORD_EYE, OnPasswordEyeClicked)
    ON_BN_CLICKED(IDC_PROFILE_RD_PASSWORD_EYE, OnRustDeskPasswordEyeClicked)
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
    DDX_Text(dx, IDC_PROFILE_ADDRESSES, m_addresses);
    DDX_Text(dx, IDC_PROFILE_USERNAME, m_username);
    DDX_Text(dx, IDC_PROFILE_PASSWORD, m_password);
    DDX_Text(dx, IDC_PROFILE_RD_ID, m_rdId);
    DDX_Text(dx, IDC_PROFILE_RD_PASSWORD, m_rdPassword);
    DDX_Control(dx, IDOK, m_btnOK);
    DDX_Control(dx, IDCANCEL, m_btnCancel);
    DDX_Control(dx, IDC_PROFILE_PASSWORD_EYE, m_passwordEye);
    DDX_Control(dx, IDC_PROFILE_RD_PASSWORD_EYE, m_rdPasswordEye);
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
    SendDlgItemMessage(IDC_PROFILE_ADDRESSES, EM_SETCUEBANNER, FALSE,
                       reinterpret_cast<LPARAM>(L"host or host:port"));
    SendDlgItemMessage(IDC_PROFILE_RD_ID, EM_SETCUEBANNER, FALSE,
                       reinterpret_cast<LPARAM>(L"123456789"));
    updateRustDeskTestButton();
    if (CWnd *password = GetDlgItem(IDC_PROFILE_PASSWORD))
        m_passwordChar = static_cast<WCHAR>(
            password->SendMessage(EM_GETPASSWORDCHAR, 0, 0));
    if (m_tooltip.Create(this)) {
        m_tooltip.AddTool(&m_passwordEye, L"Show password");
        m_tooltip.AddTool(&m_rdPasswordEye, L"Show password");
    }
    return TRUE;
}

BOOL ProfileEditDialog::PreTranslateMessage(MSG *msg)
{
    if (m_tooltip.GetSafeHwnd())
        m_tooltip.RelayEvent(msg);
    return CDialogEx::PreTranslateMessage(msg);
}

void ProfileEditDialog::setExistingNames(std::vector<std::wstring> names)
{
    m_existingNames = std::move(names);
}

void ProfileEditDialog::togglePasswordVisibility(UINT editId, PasswordEyeButton &eye)
{
    CWnd *edit = GetDlgItem(editId);
    if (!edit)
        return;
    const bool visible = !eye.visible();
    eye.setVisible(visible);
    edit->SendMessage(EM_SETPASSWORDCHAR, visible ? 0 : m_passwordChar, 0);
    edit->Invalidate(FALSE);
    if (m_tooltip.GetSafeHwnd())
        m_tooltip.UpdateTipText(visible ? L"Hide password" : L"Show password", &eye);
    edit->SetFocus();
}

void ProfileEditDialog::OnPasswordEyeClicked()
{
    togglePasswordVisibility(IDC_PROFILE_PASSWORD, m_passwordEye);
}

void ProfileEditDialog::OnRustDeskPasswordEyeClicked()
{
    togglePasswordVisibility(IDC_PROFILE_RD_PASSWORD, m_rdPasswordEye);
}

void ProfileEditDialog::OnRustDeskIdChanged()
{
    CString rdId;
    GetDlgItemText(IDC_PROFILE_RD_ID, rdId);
    m_rdId = rdId;
    updateRustDeskTestButton();
}

void ProfileEditDialog::updateRustDeskTestButton()
{
    if (CWnd *test = GetDlgItem(IDC_PROFILE_RD_TEST))
        test->EnableWindow(isRustDeskId(m_rdId));
}

void ProfileEditDialog::OnRustDeskTestClicked()
{
    UpdateData(TRUE);
    CString rdId = m_rdId;
    rdId.Trim();
    if (!isRustDeskId(rdId))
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
    if (CWnd *test = GetDlgItem(IDC_PROFILE_RD_TEST))
        test->SetWindowText(L"Test tunnel");
    updateRustDeskTestButton();
    MessageBox(message->c_str(), L"RustDesk Tunnel", ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONWARNING);
    return 0;
}

void ProfileEditDialog::OnOK()
{
    UpdateData(TRUE);

    Profile candidate;
    CString addressError;
    const bool addressesValid = readFields(candidate, addressError);

    // A malformed line leaves the address list empty, so report the line
    // itself before the "nothing to connect to" check below.
    if (!addressesValid) {
        MessageBox(addressError, L"Invalid Address", MB_OK | MB_ICONWARNING);
        return;
    }

    const ProfileEditValidationResult validation = validateProfileEditFields(
        candidate.name, !candidate.host.empty(), candidate.rustdeskId,
        m_existingNames, m_profile.name);

    if (validation == ProfileEditValidationResult::MissingRequiredField) {
        MessageBox(candidate.name.empty()
                       ? L"Name is required."
                       : L"Enter at least one address or a RustDesk ID.",
                   L"Connection Properties",
                   MB_OK | MB_ICONWARNING);
        return;
    }

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        MessageBox(L"Connection name cannot contain ',' or '\"'.",
                   L"Invalid Connection Name",
                   MB_OK | MB_ICONWARNING);
        return;
    }

    if (validation == ProfileEditValidationResult::DuplicateName) {
        CString message;
        message.Format(L"A connection named \"%s\" already exists.", candidate.name.c_str());
        MessageBox(message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
        if (CWnd *nameEdit = GetDlgItem(IDC_PROFILE_NAME)) {
            nameEdit->SetFocus();
            nameEdit->SendMessage(EM_SETSEL, 0, -1);
        }
        return;
    }

    if (!candidate.rustdeskId.empty() && !isRustDeskId(candidate.rustdeskId.c_str())) {
        MessageBox(L"RustDesk ID must be 9 digits.", L"Invalid RustDesk ID", MB_OK | MB_ICONWARNING);
        return;
    }

    m_profile = candidate;
    CDialogEx::OnOK();
}

bool ProfileEditDialog::readFields(Profile &profile, CString &error) const
{
    profile = m_profile;

    CString name = m_name;
    name.Trim();
    profile.name = static_cast<LPCWSTR>(name);

    CString username = m_username;
    username.Trim();
    profile.username = static_cast<LPCWSTR>(username);
    profile.password = static_cast<LPCWSTR>(m_password);
    profile.clipboardEnabled = true;   // no longer a UI option: always on
    profile.ignoreCertificate = true;  // no longer a UI option: always on

    CString rdId = m_rdId;
    rdId.Trim();
    profile.rustdeskId = static_cast<LPCWSTR>(rdId);
    profile.rustdeskPassword = static_cast<LPCWSTR>(m_rdPassword);
    // Domain is not edited here; whatever the profile had stays in force (a
    // DOMAIN\\user username takes precedence inside FreeRDP).

    const ProfileAddressListParse parsed =
        parseProfileAddressLines(static_cast<LPCWSTR>(m_addresses));
    if (parsed.addresses.empty()) {
        profile.host.clear();
        profile.port = 3389;
        profile.extraAddresses.clear();
    } else {
        profile.host = parsed.addresses.front().host;
        profile.port = parsed.addresses.front().port;
        profile.extraAddresses.clear();
        for (std::size_t i = 1; i < parsed.addresses.size(); ++i) {
            profile.extraAddresses.push_back(
                formatProfileAddress(parsed.addresses[i].host, parsed.addresses[i].port));
        }
    }

    if (parsed.badLine != 0) {
        error.Format(L"Line %d: \"%s\" is not a valid address. Use host or host:port.",
                     parsed.badLine,
                     parsed.badText.c_str());
        return false;
    }
    return true;
}

void ProfileEditDialog::setProfile(const Profile &profile)
{
    m_profile = profile;
    m_name = profile.name.c_str();

    CString addresses;
    for (const std::wstring &line : profileAddressLines(profile)) {
        if (!addresses.IsEmpty())
            addresses += L"\r\n";
        addresses += line.c_str();
    }
    m_addresses = addresses;

    m_username = profile.username.c_str();
    m_password = profile.password.c_str();
    m_rdId = profile.rustdeskId.c_str();
    m_rdPassword = profile.rustdeskPassword.c_str();
}

Profile ProfileEditDialog::profile() const
{
    return m_profile;
}
