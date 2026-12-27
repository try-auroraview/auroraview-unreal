#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/CoreDelegates.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Widgets/Docking/SDockTab.h"

// The build matrix is an explicit admission contract, not a claim that every
// intermediate engine or a different platform has been validated.
#if !PLATFORM_WINDOWS || !((ENGINE_MAJOR_VERSION == 4 && (ENGINE_MINOR_VERSION == 18 || ENGINE_MINOR_VERSION == 26)) || (ENGINE_MAJOR_VERSION == 5 && (ENGINE_MINOR_VERSION == 5 || ENGINE_MINOR_VERSION == 7 || ENGINE_MINOR_VERSION == 8 || ENGINE_MINOR_VERSION == 9)))
#error AuroraView supports the Win64 UE 4.18, 4.26, 5.5, 5.7, 5.8 and 5.9 build matrix only.
#endif

namespace AuroraViewCompatibility
{
inline TSharedPtr<SWindow> FindTabWindow(const TSharedPtr<SDockTab>& Tab)
{
    // FTabManager::RestoreArea_Helper intentionally omits an embedded primary
    // area's ParentWindow unless it embeds title content (UE4 and UE5). Thus
    // SDockTab::GetParentWindow is not its actual host. Resolve live widget
    // ancestry instead; an unadopted/closed tab has no inferred owner fallback.
    return Tab.IsValid() && FSlateApplication::IsInitialized()
        ? FSlateApplication::Get().FindWidgetWindow(Tab.ToSharedRef()) : TSharedPtr<SWindow>();
}

inline FSimpleMulticastDelegate& PostEngineInit()
{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    return FCoreDelegates::GetOnPostEngineInit();
#else
    return FCoreDelegates::OnPostEngineInit;
#endif
}

inline FString UInt64String(uint64 Value)
{
    return FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Value));
}

template <typename ElementType, typename AllocatorType>
inline void RemoveAtNoShrink(TArray<ElementType, AllocatorType>& Array, int32 Index, int32 Count)
{
#if ENGINE_MAJOR_VERSION >= 5
    Array.RemoveAt(Index, Count, EAllowShrinking::No);
#else
    Array.RemoveAt(Index, Count, false);
#endif
}

#if ENGINE_MAJOR_VERSION >= 5
using FTicker = FTSTicker;
using FTickerHandle = FTSTicker::FDelegateHandle;
inline FSimpleMulticastDelegate& PreExit() { return FCoreDelegates::OnEnginePreExit; }
#else
using FTicker = ::FTicker;
using FTickerHandle = FDelegateHandle;
inline FSimpleMulticastDelegate& PreExit() { return FCoreDelegates::OnPreExit; }
#endif

inline TSharedPtr<SDockTab> TryInvokeTab(const TSharedRef<FTabManager>& Manager, FName Id)
{
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION < 26
    // InvokeTab asserts if the spawner is missing on this engine.
    if (!Manager->CanSpawnTab(Id)) return nullptr;
    return Manager->InvokeTab(Id);
#else
    return Manager->TryInvokeTab(Id);
#endif
}

inline bool HasTabSpawner(const TSharedRef<FTabManager>& Manager, FName Id)
{
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION < 23
    return Manager->CanSpawnTab(Id);
#else
    return Manager->HasTabSpawner(Id);
#endif
}
}
