#if WITH_DEV_AUTOMATION_TESTS
#include "AuroraViewRuntimeModule.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

namespace
{
const FName AssetView(TEXT("DockAssetsAcceptance"));
constexpr int32 AttachmentBase64Length = (1024 * 1024 + 2) / 3 * 4;

TArray<uint8> Utf8Asset(const TCHAR* Source)
{
    const FTCHARToUTF8 Utf8(Source);
    TArray<uint8> Bytes;
    Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
    return Bytes;
}

struct FReceipt
{
    bool bReported = false;
    bool bModuleLoaded = false;
    bool bStyleLoaded = false;
    bool bAttachmentSizeAccepted = false;
    FString Phase;
    double Deadline = 0;
};

class FWaitForAssetReceipt final : public IAutomationLatentCommand
{
public:
    FWaitForAssetReceipt(FAutomationTestBase* InTest, TSharedRef<FReceipt> InReceipt)
        : Test(InTest), Receipt(InReceipt) {}

    bool Update() override
    {
        if (!Receipt->bReported && FPlatformTime::Seconds() < Receipt->Deadline) return false;
        Test->AddInfo(FString::Printf(TEXT("CEF asset check phase: %s"), *Receipt->Phase));
        Test->TestTrue(TEXT("Native CEF imported the same-origin-authorized module bytes"), Receipt->bModuleLoaded);
        Test->TestTrue(TEXT("Native CEF loaded the mounted stylesheet"), Receipt->bStyleLoaded);
        Test->TestTrue(TEXT("Native CEF delivered a 1 MiB attachment envelope"), Receipt->bAttachmentSizeAccepted);
        if (auto* Module = FModuleManager::GetModulePtr<FAuroraViewRuntimeModule>(TEXT("AuroraViewRuntime")))
            Module->Remove(AssetView);
        return true;
    }

private:
    FAutomationTestBase* Test;
    TSharedRef<FReceipt> Receipt;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuroraViewDockAssetsAcceptance, "AuroraView.Editor.DockAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAuroraViewDockAssetsAcceptance::RunTest(const FString&)
{
    auto& Module = FModuleManager::LoadModuleChecked<FAuroraViewRuntimeModule>(TEXT("AuroraViewRuntime"));
    Module.Remove(AssetView);
    FString Error;
    const FString Html = TEXT("<h1>AuroraView packaged asset smoke</h1><script>")
        TEXT("addEventListener('auroraviewready', async()=>{const client=window.auroraview;")
        TEXT("const timeout=()=>new Promise((_,reject)=>setTimeout(reject,8000));")
        TEXT("let ok=false, styled=false, phase='missing-asset-base';try{const base=window.auroraviewAssetBaseUrl;")
        TEXT("if(typeof base!=='string')throw new Error('Missing asset base');")
        TEXT("phase='asset-origin';const sameOrigin=new URL(base).origin===location.origin;")
        TEXT("phase='module';")
        TEXT("const data=await Promise.race([import(base+'assets/check.js'),timeout()]);")
        TEXT("ok=sameOrigin&&data.value===42;")
        TEXT("phase='stylesheet';await Promise.race([new Promise((resolve,reject)=>{const link=document.createElement('link');")
        TEXT("link.rel='stylesheet';link.onload=resolve;link.onerror=reject;")
        TEXT("link.href=base+'assets/check.css';document.head.append(link);}),timeout()]);")
        TEXT("styled=getComputedStyle(document.body).color==='rgb(17, 34, 51)';phase='complete';}catch(e){}")
        + FString::Printf(TEXT("await client.call('test.assets',{ok,styled,phase,attachment:'x'.repeat(%d)});")
            TEXT("},{once:true});</script>"), AttachmentBase64Length);
    if (!Module.RegisterDocked(AssetView, Html, FText::FromString(TEXT("Packaged assets")), Error))
    {
        AddError(Error);
        return false;
    }

    TMap<FString, TArray<uint8>> Invalid;
    Invalid.Add(TEXT("../escape.js"), Utf8Asset(TEXT("export const value=0;")));
    TestFalse(TEXT("Rejects paths outside the staged bundle"), Module.SetDockedAssets(AssetView, MoveTemp(Invalid), Error));
    TMap<FString, TArray<uint8>> Assets;
    Assets.Add(TEXT("assets/check.js"), Utf8Asset(TEXT("// Preserve module line breaks.\nexport const value=42;\n")));
    Assets.Add(TEXT("assets/check.css"), Utf8Asset(TEXT("body { color: rgb(17, 34, 51); }")));
    if (!Module.SetDockedAssets(AssetView, MoveTemp(Assets), Error))
    {
        AddError(Error);
        Module.Remove(AssetView);
        return false;
    }

    const auto Receipt = MakeShared<FReceipt>();
    Module.BindCall(AssetView, TEXT("test.assets"), [Receipt](const TSharedPtr<FJsonValue>& Params)
    {
        if (Params.IsValid() && Params->Type == EJson::Object)
        {
            Params->AsObject()->TryGetBoolField(TEXT("ok"), Receipt->bModuleLoaded);
            Params->AsObject()->TryGetBoolField(TEXT("styled"), Receipt->bStyleLoaded);
            Params->AsObject()->TryGetStringField(TEXT("phase"), Receipt->Phase);
            FString Attachment;
            Receipt->bAttachmentSizeAccepted = Params->AsObject()->TryGetStringField(TEXT("attachment"), Attachment)
                && Attachment.Len() == AttachmentBase64Length;
        }
        Receipt->bReported = true;
        return FAuroraViewReply::Success(MakeShared<FJsonValueBoolean>(true));
    });
    if (!Module.OpenDocked(AssetView, Error))
    {
        AddError(Error);
        Module.Remove(AssetView);
        return false;
    }
    Receipt->Deadline = FPlatformTime::Seconds() + 35;
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForAssetReceipt(this, Receipt));
    return true;
}
#endif
