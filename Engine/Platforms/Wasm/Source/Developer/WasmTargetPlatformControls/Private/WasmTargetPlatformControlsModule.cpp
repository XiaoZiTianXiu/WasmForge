// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Misc/CoreDelegates.h"
#include "Interfaces/ITargetPlatformControlsModule.h"
#include "WasmTargetPlatformControls.h"
#include "IWasmTargetPlatformSettingsModule.h"
#if WITH_EDITOR
#include "Cooker/CookArtifact.h"
#include "Interfaces/ITargetPlatform.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ICookInfo.h"
#endif

#if WITH_EDITOR
/**
 * The Wasm_ASTC texture rules as an incremental cook sees them. A texture's package records its own data and the config its
 * format choice reads, not the flavor's code, so a stage cooked before a rule change would keep its textures' old formats.
 * This cook artifact stores FWasmASTCTargetPlatformControls::CookedTextureRulesVersion, and the block sizes and HDR fallback
 * where no package records them (the -astcqualitybysize= and -astcqualitybysizehq= options, read from the command line, and
 * cook.FallbackForASTCHDRProfile), in the flavor's cook settings (Metadata/CookedSettings_WasmASTCTextureRules.txt). A stage
 * cooked without them, or with other values, is cooked again in full. Two more such inputs are left out:
 * r.SupportsTexture2DArrayStreaming and the cooker's resident mip count, which change how the engine cooks those textures on
 * every platform. A -diffonly cook (it cooks into memory and writes no package) saves every artifact's settings without
 * comparing them, so this artifact gives it the stage's recorded settings back (CalculateCurrentSettings). Not covered: legacy
 * iterative cooks (only the cooker's own settings are compared there) and cook-on-the-fly cooks (each platform's incremental
 * decision is made before the artifact registers, or without it); those need one full cook after an update (-forcerecook).
 */
class FWasmASTCTextureRulesArtifact final : public UE::Cook::ICookArtifact
{
public:
	explicit FWasmASTCTextureRulesArtifact(const FString& InPlatformName)
		: PlatformName(InPlatformName)
	{
	}

	virtual FString GetArtifactName() const override
	{
		return TEXT("WasmASTCTextureRules");
	}

	virtual FConfigFile CalculateCurrentSettings(UE::Cook::ICookInfo& CookInfo, const ITargetPlatform* TargetPlatform) override
	{
		// Only the flavor's cook has settings (an empty file is not saved, so every other platform keeps none)
		FConfigFile Settings;
		if (TargetPlatform && TargetPlatform->PlatformName() == PlatformName)
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("DIFFONLY")))
			{
				// A -diffonly cook writes no package, but the cooker saves every artifact's settings without comparing them: give it
				// the settings the stage was cooked with, so the stage keeps its record. Where none can be read the file is deleted
				// (an empty result), and the next incremental cook cooks in full
				FString Recorded;
				if (FFileHelper::LoadFileToString(Recorded, *(CookInfo.GetCookMetadataOutputFolder(TargetPlatform) / TEXT("CookedSettings_WasmASTCTextureRules.txt"))))
				{
					Settings.ProcessInputFileContents(Recorded, TEXT("CookedSettings_WasmASTCTextureRules.txt"));
				}
				return Settings;
			}
			auto Stored = [](TOptional<int32> Value) { return Value.IsSet() ? FString::FromInt(Value.GetValue()) : FString(TEXT("unset")); };
			FConfigSection Section;
			Section.Add(TEXT("CookedTextureRulesVersion"), FConfigValue(FString::FromInt(FWasmASTCTargetPlatformControls::CookedTextureRulesVersion)));
			Section.Add(TEXT("CommandLineASTCQualityBySize"), FConfigValue(Stored(FWasmASTCTargetPlatformControls::CommandLineQualityBySize(0))));
			Section.Add(TEXT("CommandLineASTCQualityBySizeHQ"), FConfigValue(Stored(FWasmASTCTargetPlatformControls::CommandLineQualityBySize(1))));
			Section.Add(TEXT("HDRFallback"), FConfigValue(TargetPlatform->GetFallbackASTCHDR().ToString()));
			Settings.Add(SectionName(), MoveTemp(Section));
		}
		return Settings;
	}

	virtual void CompareSettings(UE::Cook::Artifact::FCompareSettingsContext& Context) override
	{
		const FConfigSection* Current = Context.GetCurrent().FindSection(SectionName());
		if (!Current)
		{
			return;
		}
		const FConfigSection* Previous = Context.GetPrevious().FindSection(SectionName());
		for (const TPair<FName, FConfigValue>& Setting : *Current)
		{
			const FConfigValue* PreviousValue = Previous ? Previous->Find(Setting.Key) : nullptr;
			if (!PreviousValue || PreviousValue->GetValue() != Setting.Value.GetValue())
			{
				UE_LOG(LogTexture, Display, TEXT("Wasm_ASTC: the texture rules changed since this platform was last cooked (%s: '%s' -> '%s'), so its textures can cook to other formats: a full cook"),
					*Setting.Key.ToString(), PreviousValue ? *PreviousValue->GetValue() : TEXT(""), *Setting.Value.GetValue());
				Context.RequestFullRecook(true);
				return;
			}
		}
	}

private:
	static FString SectionName()
	{
		return TEXT("WasmASTC");
	}

	/** The flavor's target platform name (Wasm_ASTC) */
	FString PlatformName;
};
#endif

class FWasmTargetPlatformControlsModule : public ITargetPlatformControlsModule
{
public:
	virtual void StartupModule() override
	{
		// The editor commands (Wasm.LaunchOn) once the editor exists; not in commandlets (cooks)
		if (GIsEditor && !IsRunningCommandlet())
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				if (FModuleManager::Get().ModuleExists(TEXT("WasmPlatformEditor")))
				{
					FModuleManager::Get().LoadModule(TEXT("WasmPlatformEditor"));
				}
			});
		}
#if WITH_EDITOR
		ConfigureCookSessionHandle = UE::Cook::FDelegates::ConfigureCookSession.AddRaw(this, &FWasmTargetPlatformControlsModule::OnConfigureCookSession);
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		UE::Cook::FDelegates::ConfigureCookSession.Remove(ConfigureCookSessionHandle);
#endif
	}

	virtual void GetTargetPlatformControls(TArray<ITargetPlatformControls*>& TargetPlatforms, FName& PlatformSettingsModuleName) override
	{
		if (IWasmTargetPlatformSettingsModule* Settings = FModuleManager::GetModulePtr<IWasmTargetPlatformSettingsModule>(PlatformSettingsModuleName))
		{
			if (Settings->GetSettings())
			{
				TargetPlatforms.Add(new FWasmTargetPlatformControls(Settings->GetSettings()));
				// The ASTC cook flavor (Wasm_ASTC) after the vanilla platform, whose platform info it needs; the same settings
				// object (a flavor keeps no settings of its own)
				FWasmASTCTargetPlatformControls* ASTCControls = new FWasmASTCTargetPlatformControls(Settings->GetSettings());
				TargetPlatforms.Add(ASTCControls);
#if WITH_EDITOR
				ASTCPlatformName = ASTCControls->PlatformName();
#endif
			}
		}
	}

#if WITH_EDITOR
private:
	/**
	 * A cook session that cooks the ASTC flavor registers the texture-rules artifact. The cooker keeps it for its later
	 * sessions too, where any other platform gets no settings from it: no settings file and no recook
	 */
	void OnConfigureCookSession(UE::Cook::ICookInfo& CookInfo)
	{
		const bool bCooksFlavor = !ASTCPlatformName.IsEmpty() && CookInfo.GetSessionPlatforms().ContainsByPredicate(
			[this](const ITargetPlatform* Platform) { return Platform && Platform->PlatformName() == ASTCPlatformName; });
		if (bCooksFlavor)
		{
			if (!TextureRulesArtifact)
			{
				TextureRulesArtifact = new FWasmASTCTextureRulesArtifact(ASTCPlatformName);
			}
			// The cooker keeps its own reference; registering the same object in a later session of this process does nothing
			CookInfo.RegisterArtifact(TextureRulesArtifact.GetReference());
		}
	}

	TRefCountPtr<FWasmASTCTextureRulesArtifact> TextureRulesArtifact;
	FDelegateHandle ConfigureCookSessionHandle;
	FString ASTCPlatformName;
#endif
};

IMPLEMENT_MODULE(FWasmTargetPlatformControlsModule, WasmTargetPlatformControls);

#if WITH_DEV_AUTOMATION_TESTS && WITH_ENGINE && WITH_EDITOR

#include "Engine/Texture2D.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWasmASTCTextureFormatsTest, "System.Platforms.Wasm.ASTCTextureFormats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * Wasm_ASTC's names for 512x512 textures, which fit 8x8 (FWasmASTCTargetPlatformControls::GetTextureFormats): at the flavor's
 * block sizes an alpha texture (BC4) or a UI texture (AutoDXT, or DXT1 without alpha) takes the HQ size (ASTC_RGBA_HQ) and a
 * colour texture its default-size name; BC6H, BC7 and BC5 give a UI texture the same name as a world one; an HQ size that is
 * not finer than the default size, or does not fit, gives alpha and UI textures their default-size names
 */
bool FWasmASTCTextureFormatsTest::RunTest(const FString& Parameters)
{
	ITargetPlatform* Platform = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm_ASTC"));
	if (!TestNotNull(TEXT("the Wasm_ASTC target platform"), Platform))
	{
		return false;
	}
	// The flavor reads the sizes from CookerSettings, and the command-line options win over them
	if (FCString::Strifind(FCommandLine::Get(), TEXT("-astcqualitybysize")))
	{
		AddWarning(TEXT("-astcqualitybysize or -astcqualitybysizehq is on the command line and overrides the block sizes this test sets: not run"));
		return true;
	}
	static const TCHAR* const Section = TEXT("/Script/UnrealEd.CookerSettings");
	static const TCHAR* const DefaultKey = TEXT("DefaultASTCQualityBySize");
	static const TCHAR* const HQKey = TEXT("DefaultASTCQualityBySizeHQ");
	int32 OldDefault = 0, OldHQ = 0;
	const bool bHadDefault = GConfig->GetInt(Section, DefaultKey, OldDefault, GEngineIni);
	const bool bHadHQ = GConfig->GetInt(Section, HQKey, OldHQ, GEngineIni);
	ON_SCOPE_EXIT
	{
		if (bHadDefault)
		{
			GConfig->SetInt(Section, DefaultKey, OldDefault, GEngineIni);
		}
		else
		{
			GConfig->RemoveKey(Section, DefaultKey, GEngineIni);
		}
		if (bHadHQ)
		{
			GConfig->SetInt(Section, HQKey, OldHQ, GEngineIni);
		}
		else
		{
			GConfig->RemoveKey(Section, HQKey, GEngineIni);
		}
	};
	auto SetSizes = [](int32 DefaultSize, int32 HQSize)
	{
		GConfig->SetInt(Section, DefaultKey, DefaultSize, GEngineIni);
		GConfig->SetInt(Section, HQKey, HQSize, GEngineIni);
	};
	auto Make = [](TextureCompressionSettings Compression, TextureGroup Group)
	{
		UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
		const bool bHDR = Compression == TC_HDR_Compressed;
		Texture->Source.Init(512, 512, 1, 1, bHDR ? TSF_RGBA16F : TSF_BGRA8);
		Texture->CompressionSettings = Compression;
		Texture->LODGroup = Group;
		Texture->SRGB = Compression == TC_Default;
		// The texture's own Downscale, so a project's group Downscale (which a one-mip UI texture would take) cannot change the fit
		Texture->Downscale = FPerPlatformFloat(1.f);
		return Texture;
	};
	auto NameOf = [Platform](const UTexture* Texture)
	{
		TArray<TArray<FName>> Formats;
		Platform->GetTextureFormats(Texture, Formats);
		return Formats.Num() == 1 && Formats[0].Num() == 1 ? Formats[0][0] : FName();
	};
	const UTexture2D* const Alpha = Make(TC_Alpha, TEXTUREGROUP_World);
	const UTexture2D* const UI = Make(TC_Default, TEXTUREGROUP_UI);
	const UTexture2D* const Colour = Make(TC_Default, TEXTUREGROUP_World);
	// Opaque UI art (Compress Without Alpha): DXT1 in the BC set, where the AutoDXT texture above takes another branch
	UTexture2D* const OpaqueUI = Make(TC_Default, TEXTUREGROUP_UI);
	OpaqueUI->CompressionNoAlpha = true;
	const FName NameASTC_RGB(TEXT("ASTC_RGB")), NameASTC_RGBAuto(TEXT("ASTC_RGBAuto")), NameASTC_RGBA_HQ(TEXT("ASTC_RGBA_HQ"));
	// A project with Compat.UseDXT5NormalMaps gets DXT5n normal maps from the BC set, which the flavor cooks uncompressed with an
	// error at this size (not whole 6x6 blocks): the normal map pair is then not checked
	TArray<TextureCompressionSettings> SameForUI = { TC_HDR_Compressed, TC_BC7, TC_Normalmap };
	if (ITargetPlatform* BCSet = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm")))
	{
		TArray<TArray<FName>> BCNames;
		BCSet->GetTextureFormats(Make(TC_Normalmap, TEXTUREGROUP_World), BCNames);
		if (BCNames.Num() == 1 && BCNames[0].Num() == 1 && BCNames[0][0] == FName(TEXT("DXT5n")))
		{
			AddInfo(TEXT("the BC set names normal maps DXT5n (Compat.UseDXT5NormalMaps), which this flavor cooks uncompressed with an error at 512x512: TC_Normalmap not checked"));
			SameForUI.Remove(TC_Normalmap);
		}
	}

	SetSizes(2, 4);
	TestEqual(TEXT("TC_Alpha, 8x8 and 4x4"), NameOf(Alpha), NameASTC_RGBA_HQ);
	TestEqual(TEXT("TEXTUREGROUP_UI, 8x8 and 4x4"), NameOf(UI), NameASTC_RGBA_HQ);
	TestEqual(TEXT("TEXTUREGROUP_UI without alpha, 8x8 and 4x4"), NameOf(OpaqueUI), NameASTC_RGBA_HQ);
	TestEqual(TEXT("TC_Default, 8x8 and 4x4"), NameOf(Colour), NameASTC_RGBAuto);
	for (TextureCompressionSettings Compression : SameForUI)
	{
		TestEqual(*FString::Printf(TEXT("compression setting %d, UI against World"), int32(Compression)),
			NameOf(Make(Compression, TEXTUREGROUP_UI)), NameOf(Make(Compression, TEXTUREGROUP_World)));
	}
	SetSizes(2, 2);
	TestEqual(TEXT("TC_Alpha, HQ size 8x8"), NameOf(Alpha), NameASTC_RGB);
	TestEqual(TEXT("TEXTUREGROUP_UI, HQ size 8x8"), NameOf(UI), NameASTC_RGBAuto);
	TestEqual(TEXT("TEXTUREGROUP_UI without alpha, HQ size 8x8"), NameOf(OpaqueUI), NameASTC_RGB);
	SetSizes(2, 3);
	TestEqual(TEXT("TC_Alpha, HQ size 6x6"), NameOf(Alpha), NameASTC_RGB);
	TestEqual(TEXT("TEXTUREGROUP_UI, HQ size 6x6"), NameOf(UI), NameASTC_RGBAuto);
	TestEqual(TEXT("TEXTUREGROUP_UI without alpha, HQ size 6x6"), NameOf(OpaqueUI), NameASTC_RGB);
	return true;
}

#endif
