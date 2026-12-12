#include "SessionMailbox.h"
#include "BrowserDocumentStartup.h"
#include "BrowserLifecycle.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

using AuroraView::SessionMailbox;
using AuroraView::BrowserDocumentStartup;
using Document = BrowserDocumentStartup::Document;

struct TestWindow
{
    bool Visible = true;
    bool Minimized = false;
    bool IsVisible() const { return Visible; }
    bool IsWindowMinimized() const { return Minimized; }
};

struct TestBrowser
{
    bool Open = true;
    bool IsValid() const { return Open; }
};

// UE 4.18 shared handles deliberately have no conversion to bool.
template<class T>
struct LegacyHandle
{
    T* Value = nullptr;
    T* operator->() const { return Value; }
    bool operator!=(const LegacyHandle& Other) const { return Value != Other.Value; }
};

int main()
{
    int Cases = 0;
    {
        TestWindow Window;
        AuroraView::BrowserVisibility Visibility;
        assert(Visibility.Update(true, LegacyHandle<TestWindow>{&Window}, true));
        assert(Visibility.IsVisible());
        assert(Visibility.Update(true, LegacyHandle<TestWindow>{}, true));
        assert(!Visibility.IsVisible());
        TestBrowser Browser;
        using Queue = AuroraView::BrowserCloseQueue<LegacyHandle<TestBrowser>, int>;
        Queue Pending;
        Queue::Entry Entry;
        Pending.Hold({&Browser}, 42);
        assert(!Pending.TakeClosed(Entry));
        Browser.Open = false;
        assert(Pending.TakeClosed(Entry) && Entry.Context == 42);
    }
    {
        AuroraView::BrowserVisibility State;
        auto Parent = std::make_shared<TestWindow>();
        assert(!State.Update(false, Parent, false)); // Don't stall an opening background tab.
        assert(State.Update(true, Parent, false) && !State.IsVisible());
        assert(!State.Update(true, Parent, false));
        assert(State.Update(true, Parent, true) && State.IsVisible());
        assert(!State.Update(true, Parent, true));
        Parent->Minimized = true;
        assert(State.Update(true, Parent, true) && !State.IsVisible());
        Parent->Minimized = false;
        Parent->Visible = false;
        assert(!State.Update(true, Parent, true));
        Parent->Visible = true;
        assert(State.Update(true, Parent, true) && State.IsVisible());
        Parent.reset();
        assert(State.Update(true, Parent, true) && !State.IsVisible());
        Parent = std::make_shared<TestWindow>();
        assert(State.Update(true, Parent, true) && State.IsVisible());
        State = {};
        assert(State.Update(true, Parent, true)); // A replacement always gets its own initial state.
        ++Cases;
    }
    {
        using CloseQueue = AuroraView::BrowserCloseQueue<std::shared_ptr<TestBrowser>, std::string>;
        CloseQueue Queue;
        CloseQueue::Entry Closed;
        auto First = std::make_shared<TestBrowser>();
        std::weak_ptr<TestBrowser> Retired = First;
        Queue.Hold(First, "old");
        First.reset();
        assert(!Retired.expired() && !Queue.TakeClosed(Closed));
        auto Second = std::make_shared<TestBrowser>();
        Queue.Hold(Second, "other");
        Second->Open = false; // Completion can be out of order.
        assert(Queue.TakeClosed(Closed) && Closed.Context == "other");
        assert(!Queue.TakeClosed(Closed));
        Retired.lock()->Open = false;
        assert(Queue.TakeClosed(Closed) && Closed.Context == "old");
        // A reentrant context cleanup may enqueue a replacement or a failed creation.
        Queue.Hold(std::make_shared<TestBrowser>(), "replacement");
        Queue.Hold(nullptr, "failed");
        assert(Queue.TakeClosed(Closed) && Closed.Context == "failed");
        assert(Retired.expired() && !Queue.TakeClosed(Closed));
        auto Shutdown = Queue.TakeForShutdown();
        assert(Shutdown.size() == 1 && Shutdown.front().Context == "replacement");
        assert(Queue.TakeForShutdown().empty());
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        assert(M.DrainFrame().empty());
        for (std::size_t i = 0; i < SessionMailbox::MaxMessages; ++i)
            assert(M.Push(G, std::to_string(i)));
        assert(M.PushControl(G, SessionMailbox::Kind::Ready));
        auto First = M.DrainFrame();
        assert(First.size() == SessionMailbox::FrameMessages + 1);
        assert(First.front().Type == SessionMailbox::Kind::Ready);
        for (std::size_t i = 1; i < First.size(); ++i)
            assert(First[i].Payload == std::to_string(i - 1));
        assert(M.PushControl(G, SessionMailbox::Kind::LoadError));
        auto Second = M.DrainFrame();
        assert(Second.front().Type == SessionMailbox::Kind::LoadError);
        assert(Second[1].Payload == std::to_string(SessionMailbox::FrameMessages));
        M.Close();
        auto Next = M.Open();
        assert(!M.IsCurrent(Second[1].Generation) && M.DrainFrame().empty());
        assert(M.Push(Next, "new") && M.DrainFrame().front().Payload == "new");
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open(true);
        const std::string Large(SessionMailbox::PackagedMaxBytes, 'X');
        for (std::size_t i = 0; i < SessionMailbox::MaxQueuedBytes / Large.size(); ++i)
            assert(M.Push(G, Large));
        auto Batch = M.DrainFrame();
        assert(Batch.size() == 1 && Batch.front().Payload == Large);
        assert(M.Push(G, Large) && !M.CanReceive(G, 1)); // Remaining bytes still count.
        M.Close();
        G = M.Open(true);
        assert(M.Push(G, "small"));
        assert(M.Push(G, std::string(SessionMailbox::FrameBytes, 'X')));
        assert(M.Push(G, "tail"));
        assert(M.DrainFrame().size() == 1);
        Batch = M.DrainFrame();
        assert(Batch.size() == 1 && Batch.front().Payload.size() == SessionMailbox::FrameBytes);
        assert(M.DrainFrame().front().Payload == "tail" && M.DrainFrame().empty());
        ++Cases;
    }
    {
        SessionMailbox M;
        const auto Old = M.Open();
        std::atomic<bool> Start{false};
        std::thread Callback([&]() {
            while (!Start.load()) std::this_thread::yield();
            for (int i = 0; i < 4096; ++i)
            {
                M.PushControl(Old, SessionMailbox::Kind::LoadError);
                M.Push(Old, "retired");
            }
        });
        Start = true;
        M.Close();
        const auto Fresh = M.Open();
        assert(M.PushControl(Fresh, SessionMailbox::Kind::Ready) && M.Push(Fresh, "fresh"));
        Callback.join();
        const auto Work = M.DrainFrame();
        assert(Work.size() == 2 && Work.front().Type == SessionMailbox::Kind::Ready);
        assert(Work.back().Generation == Fresh && Work.back().Payload == "fresh");
        ++Cases;
    }
    {
        SessionMailbox M;
        assert(M.GetState() == SessionMailbox::State::Closed);
        assert(!M.Push(0, "closed"));
        auto G = M.Open();
        assert(G != 0 && M.Open() == 0);
        assert(M.Push(G, "opening"));
        M.SetVisible(true);
        assert(M.GetState() == SessionMailbox::State::Visible);
        M.SetVisible(false);
        assert(M.GetState() == SessionMailbox::State::Hidden);
        assert(M.Push(G, "hidden stays alive"));
        M.SetVisible(true);
        assert(M.Drain().size() == 2);
        ++Cases;
    }
    {
        SessionMailbox M;
        auto Old = M.Open();
        M.Push(Old, "must not execute");
        M.Close(); M.Close();
        assert(M.Drain().empty());
        auto Fresh = M.Open();
        assert(Fresh > Old);
        assert(!M.Push(Old, "late delivery"));
        assert(!M.IsCurrent(Old));
        assert(M.Push(Fresh, "new document"));
        ++Cases;
    }
    {
        SessionMailbox M;
        auto Old = M.Open();
        M.Push(Old, "already drained");
        auto Snapshot = M.Drain();
        M.Close(); M.Open();
        assert(!M.IsCurrent(Snapshot.front().Generation));
        ++Cases;
    }
    {
        SessionMailbox A, B;
        auto GA = A.Open(), GB = B.Open();
        A.Push(GA, "a"); B.Push(GB, "b");
        A.Close();
        assert(A.Drain().empty());
        assert(B.Drain().front().Payload == "b");
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        assert(M.Push(G, std::string(SessionMailbox::MaxBytes, 'x')));
        assert(!M.Push(G, std::string(SessionMailbox::MaxBytes + 1, 'x')));
        M.Drain();
        for (std::size_t i = 0; i < SessionMailbox::MaxMessages; ++i) assert(M.Push(G, "x"));
        assert(!M.Push(G, "overflow"));
        assert(M.Drain().size() == SessionMailbox::MaxMessages);
        assert(M.Push(G, "capacity recovered"));
        ++Cases;
    }
    {
        SessionMailbox M;
        const auto G = M.Open(true);
        const std::string Envelope(SessionMailbox::PackagedMaxBytes, 'x');
        assert(!M.CanReceive(G, Envelope.size() + 1));
        assert(!M.Push(G, Envelope + 'x'));
        const auto Capacity = SessionMailbox::MaxQueuedBytes / Envelope.size();
        for (std::size_t i = 0; i < Capacity; ++i) assert(M.Push(G, Envelope));
        assert(!M.CanReceive(G, 1));
        assert(!M.Push(G, "x"));
        assert(M.Drain().size() == Capacity);
        assert(M.Push(G, Envelope));
        M.Close();
        const auto Next = M.Open();
        assert(!M.CanReceive(G, 1));
        assert(!M.Push(Next, Envelope));
        assert(M.Push(Next, "back to the standard limit"));
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        assert(M.PushControl(G, SessionMailbox::Kind::Loaded));
        assert(!M.PushControl(G, SessionMailbox::Kind::Wire));
        assert(M.Drain().front().Type == SessionMailbox::Kind::Loaded);
        M.Close();
        assert(!M.PushControl(G, SessionMailbox::Kind::LoadError));
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        M.Push(G, "queued during exit");
        M.Stop(); M.Close(); M.Stop();
        assert(M.GetState() == SessionMailbox::State::Stopped);
        assert(M.Open() == 0 && !M.Push(G, "late"));
        assert(M.Drain().empty());
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        for (std::size_t i = 0; i < SessionMailbox::MaxMessages; ++i) assert(M.Push(G, "business"));
        assert(M.PushControl(G, SessionMailbox::Kind::Ready));
        assert(M.PushControl(G, SessionMailbox::Kind::Ready));
        assert(M.PushControl(G, SessionMailbox::Kind::Loaded));
        assert(M.PushControl(G, SessionMailbox::Kind::LoadError));
        auto Work = M.Drain();
        assert(Work.size() == SessionMailbox::MaxMessages + 3);
        assert(Work[0].Type == SessionMailbox::Kind::LoadError);
        assert(Work[1].Type == SessionMailbox::Kind::Loaded);
        assert(Work[2].Type == SessionMailbox::Kind::Ready);
        M.Close();
        for (const auto& Message : Work) assert(!M.IsCurrent(Message.Generation));
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        M.PushControl(G, SessionMailbox::Kind::Ready);
        M.Close();
        auto Fresh = M.Open();
        assert(Fresh > G && M.Drain().empty());
        assert(!M.PushControl(G, SessionMailbox::Kind::Ready));
        M.PushControl(Fresh, SessionMailbox::Kind::Ready);
        M.Stop();
        assert(M.Drain().empty());
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        std::vector<std::thread> Workers;
        std::atomic<int> Accepted{0};
        for (int i = 0; i < 8; ++i) Workers.emplace_back([&]() {
            for (int j = 0; j < 256; ++j) if (M.Push(G, "worker")) ++Accepted;
        });
        for (auto& Worker : Workers) Worker.join();
        assert(Accepted == SessionMailbox::MaxMessages);
        assert(M.Drain().size() == SessionMailbox::MaxMessages);
        ++Cases;
    }
    {
        SessionMailbox M;
        auto G = M.Open();
        std::atomic<bool> Start{false};
        std::thread Worker([&]() {
            while (!Start.load()) {}
            for (int i = 0; i < 10000; ++i) M.Push(G, "racing close");
        });
        Start = true; M.Close(); Worker.join();
        assert(M.Drain().empty() && !M.IsCurrent(G));
        ++Cases;
    }
    {
        BrowserDocumentStartup Startup;
        assert(!Startup.BeginOwnedDocument(false));
        assert(!Startup.AllowNavigation(Document::Owned, true, false));
        assert(Startup.AllowNavigation(Document::Initial, true, false));
        assert(!Startup.AllowNavigation(Document::Initial, true, false));
        assert(!Startup.BeginOwnedDocument(false));
        assert(Startup.BeginOwnedDocument(true));
        assert(!Startup.BeginOwnedDocument(true));
        assert(Startup.AllowNavigation(Document::Owned, true, false));
        assert(!Startup.AllowNavigation(Document::Owned, true, false));
        assert(!Startup.AllowNavigation(Document::Initial, true, false));
        ++Cases;
    }
    {
        BrowserDocumentStartup Startup;
        // Rejected subframes, redirects and external URLs consume no admission.
        assert(!Startup.AllowNavigation(Document::Initial, false, false));
        assert(!Startup.AllowNavigation(Document::Initial, true, true));
        assert(!Startup.AllowNavigation(Document::Other, true, false));
        assert(Startup.AllowNavigation(Document::Initial, true, false));
        assert(Startup.BeginOwnedDocument(true));
        assert(!Startup.AllowNavigation(Document::Owned, false, false));
        assert(!Startup.AllowNavigation(Document::Owned, true, true));
        assert(!Startup.AllowNavigation(Document::Other, true, false));
        assert(Startup.AllowNavigation(Document::Owned, true, false));
        ++Cases;
    }
    {
        BrowserDocumentStartup Startup;
        // The initial document can complete before delegates are installed.
        // Later ticks and duplicate completion notifications still load once.
        int Loads = 0;
        for (int i = 0; i < 20; ++i) if (Startup.BeginOwnedDocument(true)) ++Loads;
        assert(Loads == 1);
        ++Cases;
    }
    {
        BrowserDocumentStartup Retired, Fresh;
        Retired.Close(); Retired.Close();
        assert(!Retired.BeginOwnedDocument(true));
        assert(!Retired.AllowNavigation(Document::Initial, true, false));
        assert(!Retired.AllowNavigation(Document::Owned, true, false));
        assert(Fresh.BeginOwnedDocument(true));
        assert(Fresh.AllowNavigation(Document::Owned, true, false));
        Fresh.Close();
        assert(!Fresh.BeginOwnedDocument(true));
        ++Cases;
    }
    {
        SessionMailbox M;
        BrowserDocumentStartup Retired, Fresh;
        auto Old = M.Open();
        assert(M.PushControl(Old, SessionMailbox::Kind::Loaded));
        auto Delayed = M.Drain();
        M.Close(); Retired.Close();
        auto Current = M.Open();
        int Loads = 0;
        for (const auto& Message : Delayed)
            if (M.IsCurrent(Message.Generation) && Fresh.BeginOwnedDocument(true)) ++Loads;
        assert(Loads == 0 && !Retired.BeginOwnedDocument(true));
        assert(!M.PushControl(Old, SessionMailbox::Kind::Loaded));
        assert(M.PushControl(Current, SessionMailbox::Kind::Loaded));
        assert(M.IsCurrent(M.Drain().front().Generation) && Fresh.BeginOwnedDocument(true));
        ++Cases;
    }
    {
        SessionMailbox M;
        BrowserDocumentStartup Startup;
        auto G = M.Open();
        assert(M.PushControl(G, SessionMailbox::Kind::Loaded));
        assert(M.PushControl(G, SessionMailbox::Kind::LoadError));
        auto Work = M.Drain();
        assert(Work.front().Type == SessionMailbox::Kind::LoadError);
        M.Close(); Startup.Close();
        for (const auto& Message : Work) assert(!M.IsCurrent(Message.Generation));
        assert(!Startup.BeginOwnedDocument(true));
        ++Cases;
    }
    {
        BrowserDocumentStartup Startup;
        std::vector<std::thread> Workers;
        std::atomic<int> Admissions{0};
        for (int i = 0; i < 8; ++i) Workers.emplace_back([&]() {
            for (int j = 0; j < 64; ++j)
                if (Startup.AllowNavigation(Document::Initial, true, false)) ++Admissions;
        });
        for (auto& Worker : Workers) Worker.join();
        assert(Admissions == 1);
        Workers.clear(); Admissions = 0;
        for (int i = 0; i < 8; ++i) Workers.emplace_back([&]() {
            if (Startup.BeginOwnedDocument(true)) ++Admissions;
        });
        for (auto& Worker : Workers) Worker.join();
        assert(Admissions == 1);
        ++Cases;
    }
    std::cout << "PASS: " << Cases << " native browser/mailbox lifecycle and concurrency cases\n";
}
