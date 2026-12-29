#pragma once

#include "common/profiles/Profile.h"
#include "common/rdp/FreeRdpProcess.h"

#include <functional>
#include <memory>
#include <string>

struct SessionViewBounds
{
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};

class ISessionTabs
{
public:
    virtual ~ISessionTabs() = default;

    virtual int insertTab(const std::wstring &title) = 0;
    virtual void setTabTitle(int index, const std::wstring &title) = 0;
    virtual void removeTab(int index) = 0;
    virtual void clearTabs() = 0;
    virtual void setSelectedIndex(int index) = 0;
    virtual int selectedIndex() const = 0;
};

class ISessionHost
{
public:
    virtual ~ISessionHost() = default;

    virtual SessionViewBounds clientBounds() const = 0;
};

class ISessionView
{
public:
    virtual ~ISessionView() = default;

    virtual void setReconnectRequestedCallback(std::function<void()> callback) = 0;
    virtual void setConnectedCallback(std::function<void()> callback) = 0;
    virtual void connectToHost(const Profile &profile, bool consoleSession = false) = 0;
    // The snapshot this session connects/reconnects with.
    virtual const Profile &profile() const = 0;
    // Replaces the snapshot a reconnect will use, without touching the
    // live session.
    virtual void setProfile(const Profile &profile) = 0;
    virtual void reconnect() = 0;
    virtual void destroy() = 0;
    virtual bool isCreated() const = 0;
    virtual void setBounds(const SessionViewBounds &bounds) = 0;
    virtual void redraw() = 0;
    virtual void setResizeSuppressed(bool suppressed) = 0;
    virtual void flushPendingResize() = 0;
    virtual void handleHostResume(bool autoReconnect) = 0;
    virtual void show(bool visible) = 0;
    virtual void handleBecameVisible() = 0;
    virtual void focus() = 0;
    // Drops every key the view believes is held, on the host too. Called when
    // the main window deactivates: WM_KILLFOCUS is not guaranteed to reach the
    // view first, and a modifier left down on the host outlives the switch.
    virtual void releaseHeldKeys() {}
    virtual FreeRdpProcess::ConnectionInfo connectionInfo() const = 0;
    virtual bool isConnected() const = 0;
    virtual bool isSessionEnded() const = 0;   // Finished/failed, safe to replace
};

class ISessionViewFactory
{
public:
    virtual ~ISessionViewFactory() = default;

    virtual std::unique_ptr<ISessionView> createView(const SessionViewBounds &bounds) = 0;
};
