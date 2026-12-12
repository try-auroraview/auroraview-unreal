#pragma once

#include <utility>
#include <vector>

namespace AuroraView
{
// Owned by the GameThread. Keep the initial document running until the
// handshake completes, even when Slate has yet to adopt a restored dock.
class BrowserVisibility final
{
public:
    template<class WindowPtr>
    bool Update(bool Ready, const WindowPtr& Parent, bool Foreground)
    {
        if (!Ready) return false;
        // UE 4.18 TSharedPtr has comparison but no boolean conversion.
        const bool Visible = Foreground && Parent != WindowPtr{} &&
            Parent->IsVisible() && !Parent->IsWindowMinimized();
        if (Known && Visible == WasVisible) return false;
        Known = true;
        WasVisible = Visible;
        return true;
    }

    bool IsVisible() const { return WasVisible; }

private:
    bool Known = false;
    bool WasVisible = false;
};

// CloseBrowser(force, false) posts a task. UE clears the native handle only
// at the end of OnBrowserClosed, after IsClosing has already become true.
// Keep the native window and its private context together across ticks.
template<class BrowserPtr, class ContextId>
class BrowserCloseQueue final
{
public:
    struct Entry
    {
        BrowserPtr Browser;
        ContextId Context;
    };

    void Hold(BrowserPtr Browser, ContextId Context)
    {
        Pending.push_back({std::move(Browser), std::move(Context)});
    }

    // Detach before invoking any host code. UnregisterContext can pump
    // native messages, including a close or reopen of the same logical view.
    bool TakeClosed(Entry& Out)
    {
        for (auto It = Pending.begin(); It != Pending.end(); ++It)
        {
            if (It->Browser != BrowserPtr{} && It->Browser->IsValid()) continue;
            Entry Closed = std::move(*It);
            if (&*It != &Pending.back()) *It = std::move(Pending.back());
            Pending.pop_back();
            // Replacing Out can release the previous browser's last reference.
            Out = std::move(Closed);
            return true;
        }
        return false;
    }

    std::vector<Entry> TakeForShutdown()
    {
        std::vector<Entry> Remaining;
        Remaining.swap(Pending);
        return Remaining;
    }

private:
    std::vector<Entry> Pending;
};
}
