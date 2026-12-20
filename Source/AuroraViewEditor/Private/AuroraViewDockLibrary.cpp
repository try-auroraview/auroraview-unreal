#include "AuroraViewDockLibrary.h"
#include "AuroraViewRuntimeModule.h"
#include "Dom/JsonObject.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString UAuroraViewDockCallHandler::HandleDockCall_Implementation(
    const FString& Method, const FString& ParamsJson)
{
    return TEXT("{\"error\":\"The native dock handler is unavailable\"}");
}

bool UAuroraViewDockLibrary::OpenPackagedDock(
    FName Id, const FString& TrustedHtmlFragment, const FText& Title,
    const TArray<FAuroraViewDockAsset>& Assets, const TArray<FString>& Methods,
    UAuroraViewDockCallHandler* Handler, FString& OutError)
{
    OutError.Empty();
    if (!IsInGameThread() || !IsValid(Handler))
    {
        OutError = TEXT("A packaged dock requires a live Editor handler on the game thread");
        return false;
    }

    TSet<FString> UniqueMethods;
    for (const FString& Method : Methods)
    {
        if (Method.IsEmpty() || Method.Len() > 256 || UniqueMethods.Contains(Method))
        {
            OutError = TEXT("Invalid or repeated dock method");
            return false;
        }
        UniqueMethods.Add(Method);
    }

    TMap<FString, TArray<uint8>> Files;
    for (const FAuroraViewDockAsset& Asset : Assets)
    {
        if (Files.Contains(Asset.RelativePath))
        {
            OutError = TEXT("Repeated dock asset path");
            return false;
        }
        Files.Add(Asset.RelativePath, Asset.Bytes);
    }

    auto& Module = FModuleManager::LoadModuleChecked<FAuroraViewRuntimeModule>(TEXT("AuroraViewRuntime"));
    if (!Module.RegisterDocked(Id, TrustedHtmlFragment, Title, OutError)) return false;
    if (!Module.SetDockedAssets(Id, MoveTemp(Files), OutError))
    {
        Module.Remove(Id);
        return false;
    }

    const TWeakObjectPtr<UAuroraViewDockCallHandler> Weak(Handler);
    for (const FString& Method : Methods)
    {
        if (!Module.BindCall(Id, Method, [Weak, Method](const TSharedPtr<FJsonValue>& Params)
        {
            auto* Target = Weak.Get();
            if (!Target)
                return FAuroraViewReply::Failure(TEXT("HostUnavailable"), TEXT("The native dock handler is unavailable"));
            if (!Params.IsValid() || Params->Type != EJson::Object)
                return FAuroraViewReply::Failure(TEXT("InvalidParams"), TEXT("Expected an object parameter"), TEXT("INVALID_PARAMS"));

            FString Input;
            const auto Writer = TJsonWriterFactory<>::Create(&Input);
            FJsonSerializer::Serialize(Params->AsObject().ToSharedRef(), Writer);
            const FString Reply = Target->HandleDockCall(Method, Input);
            TSharedPtr<FJsonObject> Envelope;
            if (Reply.Len() > 4 * 1024 * 1024
                || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Reply), Envelope)
                || !Envelope.IsValid())
                return FAuroraViewReply::Failure(TEXT("HostReplyError"), TEXT("Invalid native dock reply"));

            if (const auto* Value = Envelope->Values.Find(TEXT("value")))
                return FAuroraViewReply::Success(*Value);
            FString Error;
            Envelope->TryGetStringField(TEXT("error"), Error);
            return FAuroraViewReply::Failure(TEXT("HostReplyError"), Error.Left(256));
        }))
        {
            OutError = TEXT("Could not bind a packaged dock method");
            Module.Remove(Id);
            return false;
        }
    }

    if (Module.OpenDocked(Id, OutError)) return true;
    Module.Remove(Id);
    return false;
}

bool UAuroraViewDockLibrary::ClosePackagedDock(FName Id)
{
    if (!IsInGameThread()) return false;
    auto* Module = FModuleManager::GetModulePtr<FAuroraViewRuntimeModule>(TEXT("AuroraViewRuntime"));
    return Module && Module->Remove(Id);
}

bool UAuroraViewDockLibrary::IsPackagedDockOpen(FName Id)
{
    if (!IsInGameThread()) return false;
    auto* Module = FModuleManager::GetModulePtr<FAuroraViewRuntimeModule>(TEXT("AuroraViewRuntime"));
    return Module && Module->GetGeneration(Id) != 0;
}

int32 UAuroraViewDockLibrary::GetPackagedDockMessageLimit()
{
    return FAuroraViewRuntimeModule::GetPackagedDockMessageLimit();
}
