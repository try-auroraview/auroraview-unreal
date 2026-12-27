#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace AuroraView
{
// UE-independent transport ownership, used directly by the native adapter.
// This does not implement RPC, promises, or a second WebView engine.
class SessionMailbox final
{
public:
    enum class State { Closed, Opening, Visible, Hidden, Stopped };
    enum class Kind { Wire, Loaded, LoadError, Ready };
    struct Message { std::uint64_t Generation; std::string Payload; Kind Type = Kind::Wire; };
    static constexpr std::size_t MaxMessages = 256;
    static constexpr std::size_t MaxBytes = 65536;
    static constexpr std::size_t PackagedMaxBytes = 2 * 1024 * 1024;
    static constexpr std::size_t MaxQueuedBytes = MaxMessages * MaxBytes;

    std::uint64_t Open(bool PackagedDock = false)
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        if (Current != State::Closed) return 0;
        ++Generation;
        MessageLimit = PackagedDock ? PackagedMaxBytes : MaxBytes;
        Current = State::Opening;
        return Generation;
    }
    bool CanReceive(std::uint64_t Epoch, std::size_t Size) const
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        return HasCapacity(Epoch, Size);
    }
    bool Push(std::uint64_t Epoch, std::string Payload)
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        if (!HasCapacity(Epoch, Payload.size())) return false;
        QueuedBytes += Payload.size();
        Queue.push_back({Epoch, std::move(Payload)});
        return true;
    }
    bool PushControl(std::uint64_t Epoch, Kind Type)
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        if (!Accepts(Epoch) || Type == Kind::Wire) return false;
        // Lifecycle signals are coalesced in reserved slots, never compete with
        // business RPC capacity, and cannot be lost under startup backpressure.
        switch (Type)
        {
        case Kind::Loaded: Loaded = true; break;
        case Kind::LoadError: LoadError = true; break;
        case Kind::Ready: Ready = true; break;
        default: return false;
        }
        return true;
    }
    // Match the control host's eight requests per tick. A packaged message
    // larger than the byte budget gets a batch of its own, so it can progress.
    static constexpr std::size_t FrameMessages = 8;
    static constexpr std::size_t FrameBytes = FrameMessages * MaxBytes;

    std::vector<Message> DrainFrame() { return Drain(FrameMessages, FrameBytes); }

    std::vector<Message> Drain(std::size_t CountLimit = MaxMessages, std::size_t ByteLimit = MaxQueuedBytes)
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        std::vector<Message> Result;
        if (Queue.empty() && !LoadError && !Loaded && !Ready) return Result;
        const auto Count = Queue.size() < CountLimit ? Queue.size() : CountLimit;
        Result.reserve(Count + 3);
        // Failure takes priority and will invalidate the later wire messages.
        if (LoadError) Result.push_back({Generation, {}, Kind::LoadError});
        if (Loaded) Result.push_back({Generation, {}, Kind::Loaded});
        if (Ready) Result.push_back({Generation, {}, Kind::Ready});
        Loaded = LoadError = Ready = false;
        std::size_t Bytes = 0;
        for (std::size_t Index = 0; Index < Count; ++Index)
        {
            const auto Size = Queue.front().Payload.size();
            if (Index > 0 && Bytes + Size > ByteLimit) break;
            Bytes += Size;
            Result.push_back(std::move(Queue.front()));
            Queue.pop_front();
        }
        QueuedBytes -= Bytes;
        return Result;
    }
    bool IsCurrent(std::uint64_t Epoch) const
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        return Accepts(Epoch);
    }
    void SetVisible(bool Visible)
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        if (Current != State::Closed && Current != State::Stopped)
            Current = Visible ? State::Visible : State::Hidden;
    }
    void Close()
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        Queue.clear();
        QueuedBytes = 0;
        Loaded = LoadError = Ready = false;
        if (Current != State::Stopped) Current = State::Closed;
    }
    void Stop()
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        Queue.clear();
        QueuedBytes = 0;
        Loaded = LoadError = Ready = false;
        Current = State::Stopped;
    }
    State GetState() const
    {
        std::lock_guard<std::mutex> Guard(Mutex);
        return Current;
    }
private:
    bool HasCapacity(std::uint64_t Epoch, std::size_t Size) const
    {
        return Accepts(Epoch) && Size <= MessageLimit && Queue.size() < MaxMessages
            && Size <= MaxQueuedBytes - QueuedBytes;
    }
    bool Accepts(std::uint64_t Epoch) const
    {
        return Epoch == Generation && Current != State::Closed && Current != State::Stopped;
    }
    mutable std::mutex Mutex;
    State Current = State::Closed;
    std::uint64_t Generation = 0;
    std::size_t MessageLimit = MaxBytes;
    std::size_t QueuedBytes = 0;
    bool Loaded = false;
    bool LoadError = false;
    bool Ready = false;
    std::deque<Message> Queue;
};
}
