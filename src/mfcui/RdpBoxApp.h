#pragma once

#include <afxwin.h>

#include <cstdint>
#include <string>
#include <vector>

class CRdpBoxApp : public CWinApp
{
    DECLARE_MESSAGE_MAP()

public:
    void setStartupConnectionNames(std::vector<std::wstring> connectionNames,
                                   std::vector<std::wstring> consoleConnectionNames);
    const std::vector<std::wstring> &startupConnectionNames() const;
    BOOL InitInstance() override;
    int ExitInstance() override;

private:
    bool ensurePasswordProtectionReady();
    void cleanupSubsystems();

    bool m_comInitialized = false;
    bool m_wsaInitialized = false;
    std::vector<std::wstring> m_startupConnectionNames;
    std::vector<std::wstring> m_startupConsoleConnectionNames;
};

extern CRdpBoxApp theApp;
