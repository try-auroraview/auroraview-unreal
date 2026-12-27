#pragma once

#include "CoreMinimal.h"

class IWebBrowserSingleton;

namespace AuroraView
{
using FDockAssets = TSharedPtr<const TMap<FString, TArray<uint8>>, ESPMode::ThreadSafe>;

bool ValidateDockAssets(const TMap<FString, TArray<uint8>>& Assets, FString& OutError);

// A lease exposes only the bytes registered for the corresponding presentation.
class FDockAssetLease final
{
public:
    FDockAssetLease() = default;
    ~FDockAssetLease();
    FDockAssetLease(const FDockAssetLease&) = delete;
    FDockAssetLease& operator=(const FDockAssetLease&) = delete;

    bool Open(IWebBrowserSingleton& Browser, FDockAssets Assets);
    void Close();
    FString BaseUrl() const;

private:
    FString Key;
};
}
