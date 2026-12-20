#pragma once

#include <afxwin.h>

// A rounded light-grey panel with a small uppercase caption, used to group
// fields in the profile dialog (RDP / RustDesk). Child controls are placed on
// top of it in the dialog template.
class CardStatic : public CStatic
{
    DECLARE_DYNAMIC(CardStatic)

public:
    void setCaption(const CString &caption);

protected:
    void DrawItem(LPDRAWITEMSTRUCT drawItem) override;

private:
    CString m_caption;
};
