#include "AuroraViewDockAssets.h"
#include "IWebBrowserSchemeHandler.h"
#include "IWebBrowserSingleton.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

namespace AuroraView
{
namespace
{
constexpr int64 MaxAssetBytes = 32 * 1024 * 1024;
constexpr int32 MaxAssetFiles = 512;
const TCHAR* AssetHost = TEXT("assets.auroraview.invalid");
const TCHAR* AssetOrigin = TEXT("https://assets.auroraview.invalid/");

const TCHAR* AssetMime(const FString& Path)
{
    const FString Extension = FPaths::GetExtension(Path).ToLower();
    if (Extension == TEXT("js") || Extension == TEXT("mjs")) return TEXT("text/javascript");
    if (Extension == TEXT("css")) return TEXT("text/css");
    if (Extension == TEXT("png")) return TEXT("image/png");
    if (Extension == TEXT("webp")) return TEXT("image/webp");
    if (Extension == TEXT("jpg") || Extension == TEXT("jpeg")) return TEXT("image/jpeg");
    if (Extension == TEXT("svg")) return TEXT("image/svg+xml");
    if (Extension == TEXT("woff2")) return TEXT("font/woff2");
    return nullptr;
}

bool IsAssetPath(const FString& Path)
{
    if (Path.IsEmpty() || Path.Len() > 240 || Path.StartsWith(TEXT("/")) || Path.EndsWith(TEXT("/"))) return false;
    for (const TCHAR C : Path)
    {
        const bool bAsciiLetter = (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z');
        const bool bDigit = C >= '0' && C <= '9';
        if (!bAsciiLetter && !bDigit && C != '/' && C != '-' && C != '_' && C != '.') return false;
    }
    TArray<FString> Parts;
    Path.ParseIntoArray(Parts, TEXT("/"), false);
    for (const FString& Part : Parts)
    {
        if (Part.IsEmpty() || Part == TEXT(".") || Part == TEXT("..")) return false;
    }
    return true;
}

class FDockAssetResponse final : public IWebBrowserSchemeHandler
{
public:
    FDockAssetResponse(FDockAssets InAssets, const TArray<uint8>& InBytes, const TCHAR* InMime)
        : Assets(MoveTemp(InAssets)), Bytes(InBytes), Mime(InMime) {}

    bool ProcessRequest(const FString&, const FString&, const FSimpleDelegate& OnHeadersReady) override
    {
        OnHeadersReady.ExecuteIfBound();
        return true;
    }

    void GetResponseHeaders(IHeaders& Headers) override
    {
        Headers.SetStatusCode(200);
        Headers.SetMimeType(Mime);
        Headers.SetContentLength(Bytes.Num());
        Headers.SetHeader(TEXT("Cache-Control"), TEXT("no-store"));
        Headers.SetHeader(TEXT("X-Content-Type-Options"), TEXT("nosniff"));
    }

    bool ReadResponse(uint8* Out, int32 Capacity, int32& Count, const FSimpleDelegate&) override
    {
        Count = FMath::Min(FMath::Max(Capacity, 0), Bytes.Num() - Offset);
        if (Count == 0) return false;
        FMemory::Memcpy(Out, Bytes.GetData() + Offset, Count);
        Offset += Count;
        return true;
    }

    void Cancel() override {}

private:
    FDockAssets Assets;
    const TArray<uint8>& Bytes;
    const TCHAR* Mime;
    int32 Offset = 0;
};

class FDockAssetRouter final : public IWebBrowserSchemeHandlerFactory
{
public:
    bool Mount(IWebBrowserSingleton& Browser, const FString& Key, FDockAssets Mounted)
    {
        check(IsInGameThread());
        if (!bRegistered)
        {
            bRegistered = Browser.RegisterSchemeHandlerFactory(TEXT("https"), AssetHost, this);
            if (!bRegistered) return false;
        }
        FScopeLock Guard(&Mutex);
        Mounts.Add(Key, MoveTemp(Mounted));
        return true;
    }

    void Unmount(const FString& Key)
    {
        FScopeLock Guard(&Mutex);
        Mounts.Remove(Key);
    }

    TUniquePtr<IWebBrowserSchemeHandler> Create(FString Verb, FString Url) override
    {
        if (Verb != TEXT("GET") || !Url.RemoveFromStart(AssetOrigin, ESearchCase::CaseSensitive)) return nullptr;
        FString Key, Path;
        if (!Url.Split(TEXT("/"), &Key, &Path)) return nullptr;
        FScopeLock Guard(&Mutex);
        const FDockAssets* Mounted = Mounts.Find(Key);
        if (!Mounted) return nullptr;
        const auto* Bytes = (*Mounted)->Find(Path);
        if (!Bytes) return nullptr;
        return MakeUnique<FDockAssetResponse>(*Mounted, *Bytes, AssetMime(Path));
    }

private:
    FCriticalSection Mutex;
    TMap<FString, FDockAssets> Mounts;
    bool bRegistered = false;
};

FDockAssetRouter& Router()
{
    // The engine retains a raw factory pointer in open CEF contexts even after
    // unregistering. Keep one router until process exit and retire each mount
    // on close. The runtime module disallows dynamic unloading.
    static auto* RouterInstance = new FDockAssetRouter();
    return *RouterInstance;
}
}

bool ValidateDockAssets(const TMap<FString, TArray<uint8>>& Assets, FString& OutError)
{
    if (Assets.Num() > MaxAssetFiles)
    {
        OutError = TEXT("Too many frontend assets");
        return false;
    }
    int64 TotalBytes = 0;
    for (const auto& Pair : Assets)
    {
        TotalBytes += Pair.Value.Num();
        if (TotalBytes > MaxAssetBytes || !IsAssetPath(Pair.Key) || !AssetMime(Pair.Key))
        {
            OutError = TEXT("Frontend assets contain an invalid path, type or size");
            return false;
        }
    }
    return true;
}

FDockAssetLease::~FDockAssetLease() { Close(); }

bool FDockAssetLease::Open(IWebBrowserSingleton& Browser, FDockAssets Assets)
{
    Close();
    const FString NextKey = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    if (!Router().Mount(Browser, NextKey, MoveTemp(Assets))) return false;
    Key = NextKey;
    return true;
}

void FDockAssetLease::Close()
{
    if (Key.IsEmpty()) return;
    Router().Unmount(Key);
    Key.Empty();
}

FString FDockAssetLease::BaseUrl() const
{
    return Key.IsEmpty() ? FString() : FString(AssetOrigin) + Key + TEXT("/");
}
}
