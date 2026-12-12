#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AuroraViewDockLibrary.generated.h"

USTRUCT(BlueprintType)
struct AURORAVIEWEDITOR_API FAuroraViewDockAsset
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AuroraView")
    FString RelativePath;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AuroraView")
    TArray<uint8> Bytes;
};

UCLASS(Blueprintable)
class AURORAVIEWEDITOR_API UAuroraViewDockCallHandler : public UObject
{
    GENERATED_BODY()

public:
    // Called on the game thread. Return {"value":...} or {"error":"..."}.
    // Start long work off-thread and return a ticket immediately.
    UFUNCTION(BlueprintNativeEvent, Category="AuroraView")
    FString HandleDockCall(const FString& Method, const FString& ParamsJson);

    virtual FString HandleDockCall_Implementation(const FString& Method, const FString& ParamsJson);
};

UCLASS()
class AURORAVIEWEDITOR_API UAuroraViewDockLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    // For trusted Editor modules and scripts. Verify the source archive before
    // passing its asset bytes here. The caller owns Handler while the dock lives.
    UFUNCTION(BlueprintCallable, Category="AuroraView")
    static bool OpenPackagedDock(FName Id, const FString& TrustedHtmlFragment, const FText& Title,
        const TArray<FAuroraViewDockAsset>& Assets, const TArray<FString>& Methods,
        UAuroraViewDockCallHandler* Handler, FString& OutError);

    UFUNCTION(BlueprintCallable, Category="AuroraView")
    static bool ClosePackagedDock(FName Id);

    UFUNCTION(BlueprintPure, Category="AuroraView")
    static bool IsPackagedDockOpen(FName Id);

    UFUNCTION(BlueprintPure, Category="AuroraView")
    static int32 GetPackagedDockMessageLimit();
};
