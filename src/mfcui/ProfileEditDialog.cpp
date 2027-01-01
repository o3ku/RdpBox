#include "ProfileEditDialog.h"
#include "mfcui/FlatMessageDialog.h"


#include "common/profiles/AddressLineEdit.h"
#include "common/ui/ProfileEditBehavior.h"
#include "mfcui/DialogStyle.h"
#include "resources/resource.h"

#include <vector>

IMPLEMENT_DYNAMIC(ProfileEditDialog, CDialogEx)

BEGIN_MESSAGE_MAP(ProfileEditDialog, CDialogEx)
    ON_WM_CTLCOLOR()
    ON_BN_CLICKED(IDC_PROFILE_PASSWORD_EYE, OnPasswordEyeClicked)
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
    DDX_Text(dx, IDC_PROFILE_DESCRIPTION, m_description);
    DDX_Control(dx, IDOK, m_btnOK);
    DDX_Control(dx, IDCANCEL, m_btnCancel);
    DDX_Control(dx, IDC_PROFILE_PASSWORD_EYE, m_passwordEye);
}

BOOL ProfileEditDialog::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    DialogStyle::clipChildren(this);

    m_dialogBrush.CreateSolidBrush(Win10Theme::kSurface);
    DialogStyle::makeFlatOwnerDraw(m_btnOK, true);
    DialogStyle::makeFlatOwnerDraw(m_btnCancel);
    const UINT editIds[] = {IDC_PROFILE_NAME, IDC_PROFILE_USERNAME,
                            IDC_PROFILE_PASSWORD, IDC_PROFILE_ADDRESSES,
                            IDC_PROFILE_DESCRIPTION};
    for (int i = 0; i < 5; ++i)
        DialogStyle::flattenEdit(GetDlgItem(editIds[i]), m_flatEdits[i]);
    SendDlgItemMessage(IDC_PROFILE_ADDRESSES, EM_SETCUEBANNER, FALSE,
                       reinterpret_cast<LPARAM>(L"host or host:port"));
    if (CWnd *password = GetDlgItem(IDC_PROFILE_PASSWORD))
        m_passwordChar = static_cast<WCHAR>(
            password->SendMessage(EM_GETPASSWORDCHAR, 0, 0));
    if (m_tooltip.Create(this)) {
        DialogStyle::styleTooltip(m_tooltip);
        m_tooltip.AddTool(&m_passwordEye, L"Show password");
    }
    return TRUE;
}

BOOL ProfileEditDialog::PreTranslateMessage(MSG *msg)
{
    if (m_tooltip.GetSafeHwnd())
        m_tooltip.RelayEvent(msg);
    // Addresses editor only: Ctrl+/ toggles the '#' disabled marker,
    // Ctrl+Up/Down moves whole lines. Scoped to this dialog's edit
    // control, so remote-session keys are never touched.
    if (msg->message == WM_KEYDOWN
        && (GetKeyState(VK_CONTROL) & 0x8000) != 0
        && (msg->wParam == VK_OEM_2 || msg->wParam == VK_UP || msg->wParam == VK_DOWN)) {
        CWnd *addresses = GetDlgItem(IDC_PROFILE_ADDRESSES);
        if (addresses && msg->hwnd == addresses->GetSafeHwnd()) {
            CString text;
            addresses->GetWindowText(text);
            DWORD selStart = 0;
            DWORD selEnd = 0;
            addresses->SendMessage(EM_GETSEL, reinterpret_cast<WPARAM>(&selStart),
                                   reinterpret_cast<LPARAM>(&selEnd));
            const std::wstring wide(static_cast<LPCWSTR>(text));
            const AddressTextEdit edit = msg->wParam == VK_OEM_2
                ? toggleAddressLineComments(wide, selStart, selEnd)
                : moveAddressLines(wide, selStart, selEnd,
                                   msg->wParam == VK_UP ? -1 : 1);
            if (edit.changed) {
                addresses->SendMessage(EM_SETSEL, 0, -1);
                addresses->SendMessage(EM_REPLACESEL, TRUE,
                                       reinterpret_cast<LPARAM>(edit.text.c_str()));
                addresses->SendMessage(EM_SETSEL,
                                       static_cast<WPARAM>(edit.selectionStart),
                                       static_cast<LPARAM>(edit.selectionEnd));
            }
            return TRUE;
        }
    }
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

HBRUSH ProfileEditDialog::OnCtlColor(CDC *dc, CWnd *window, UINT ctlColor)
{
    if (HBRUSH brush = DialogStyle::ctlColor(dc, window, ctlColor, m_dialogBrush)) {
        // The hint under Addresses is secondary text, like the
        // Connections header/empty-state text.
        if (window && window->GetDlgCtrlID() == IDC_PROFILE_HINT)
            dc->SetTextColor(Win10Theme::kTextSubtle);
        return brush;
    }
    return CDialogEx::OnCtlColor(dc, window, ctlColor);
}

void ProfileEditDialog::OnPasswordEyeClicked()
{
    togglePasswordVisibility(IDC_PROFILE_PASSWORD, m_passwordEye);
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
        flatMessageBox(this, addressError, L"Invalid Address", MB_OK | MB_ICONWARNING);
        return;
    }

    const ProfileEditValidationResult validation = validateProfileEditFields(
        candidate.name, !profileAddresses(candidate).empty(),
        m_existingNames, m_profile.name);

    if (validation == ProfileEditValidationResult::MissingRequiredField) {
        flatMessageBox(this, candidate.name.empty()
                       ? L"Name is required."
                       : L"Enter at least one enabled address.",
                   L"Connection Properties",
                   MB_OK | MB_ICONWARNING);
        return;
    }

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        flatMessageBox(this, L"Connection name cannot contain ',' or '\"'.",
                   L"Invalid Connection Name",
                   MB_OK | MB_ICONWARNING);
        return;
    }

    if (validation == ProfileEditValidationResult::DuplicateName) {
        CString message;
        message.Format(L"A connection named \"%s\" already exists.", candidate.name.c_str());
        flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
        if (CWnd *nameEdit = GetDlgItem(IDC_PROFILE_NAME)) {
            nameEdit->SetFocus();
            nameEdit->SendMessage(EM_SETSEL, 0, -1);
        }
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
    CString description = m_description;
    description.Trim();
    profile.description = static_cast<LPCWSTR>(description);
    profile.password = static_cast<LPCWSTR>(m_password);


    const ProfileAddressListParse parsed =
        parseProfileAddressLines(static_cast<LPCWSTR>(m_addresses));
    applyProfileAddressLines(profile, parsed);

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
    m_description = profile.description.c_str();
    m_password = profile.password.c_str();
}

Profile ProfileEditDialog::profile() const
{
    return m_profile;
}
