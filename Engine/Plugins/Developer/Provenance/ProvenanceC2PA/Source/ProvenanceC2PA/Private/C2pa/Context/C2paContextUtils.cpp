// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Context/C2paContextUtils.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Settings/ConfiguredPathUtilsC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/ProvenanceSettingsGlobalC2PA.h"
#include "Settings/ProvenanceSettingsPerUserC2PA.h"
#include "Templates/SharedPointer.h"
#include "UObject/UObjectGlobals.h"

namespace UE::ProvenanceC2PA::ContextDetail
{
/** Settings values are JSON fragments, so a boolean is the bare literal and not a quoted string. */
constexpr const char* EnabledValue = "true";
constexpr const char* DisabledValue = "false";

/** The library reports success as 0 and every failure as a negative value. */
constexpr int32 SuccessCode = 0;

static bool SetValue(C2paFFI::C2paSettings& Settings, const char* Path, const char* Value)
{
	if (C2paFFI::c2pa_settings_set_value(&Settings, Path, Value) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not set the C2PA setting '%hs' to '%hs'. %ls",
			Path, Value, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}

/** @return One entry of trust.anchors holding the certificates in InFile, or null if it could not be read, with the reason logged. */
static TSharedPtr<FJsonObject> MakeTrustAnchor(const FFilePath& InFile)
{
	using namespace Keys::Library::TrustSettings;

	if (InFile.FilePath.IsEmpty())
	{
		return nullptr;
	}

	const FString Path = ConfiguredPathUtils::ToAbsolute(InFile.FilePath);
	FString Certificates;
	if (!FFileHelper::LoadFileToString(Certificates, *Path))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read the trust anchor file '%ls', so the certificates in it are not trusted.", *Path);
		return nullptr;
	}

	const TSharedRef<FJsonObject> Anchor = MakeShared<FJsonObject>();
	Anchor->SetStringField(TrustUriKey, InFile.FilePath);
	Anchor->SetStringField(TrustKindKey, ManifestTrustKind);
	Anchor->SetStringField(TrustAnchorsKey, Certificates);
	return Anchor;
}

/** @return The settings JSON holding every anchor InTrustSettings names, or empty if none could be read. */
static FString MakeTrustAnchorsJson(const FTrustSettings& InTrustSettings)
{
	using namespace Keys::Library::TrustSettings;

	TArray<TSharedPtr<FJsonValue>> Anchors;
	for (const FFilePath& File : InTrustSettings.TrustAnchorFiles)
	{
		if (const TSharedPtr<FJsonObject> Anchor = MakeTrustAnchor(File))
		{
			Anchors.Add(MakeShared<FJsonValueObject>(Anchor));
		}
	}

	if (Anchors.IsEmpty())
	{
		return FString();
	}

	const TSharedRef<FJsonObject> Trust = MakeShared<FJsonObject>();
	Trust->SetArrayField(AnchorsKey, MoveTemp(Anchors));
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetObjectField(TrustKey, Trust);

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return Json;
}

/** Leaves Settings without trust anchors if they cannot be applied, so every signer is then reported as untrusted. */
static void ApplyTrustAnchors(C2paFFI::C2paSettings& Settings, const FTrustSettings& InTrustSettings)
{
	const FString Json = MakeTrustAnchorsJson(InTrustSettings);
	if (Json.IsEmpty())
	{
		return;
	}

	const auto JsonUtf8 = StringCast<UTF8CHAR>(*Json);
	const int32 UpdateResult = C2paFFI::c2pa_settings_update_from_string(
		&Settings, reinterpret_cast<const char*>(JsonUtf8.Get()), Keys::Library::TrustSettings::SettingsFormat
		);
	if (UpdateResult != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not apply the C2PA trust anchors, so no signer is trusted. %ls", *C2paErrorUtils::ConsumeLastError());
	}
}

/**
 * @param bInVerifyAfterReading Whether a manifest is validated as it is read. @see CreateWorkingStoreReadContext
 * @param InSigner Attached to the context when given. Taken over on every path, so callers must not free it.
 * @return The context, or null on failure with the reason already logged.
 */
static C2paFFI::C2paContext* CreateContext(
	const FContextSettings& InContextSettings, const FTrustSettings& InTrustSettings, bool bInVerifyAfterReading, C2paFFI::FC2paSigner* InSigner
	)
{
	using namespace Keys::Library::SettingsPaths;

	// Held here rather than freed at each early return, and cleared the moment the context builder takes it over.
	C2paFFI::FC2paSigner* SignerToFree = InSigner;
	ON_SCOPE_EXIT
	{
		if (SignerToFree)
		{
			C2paFFI::c2pa_free(SignerToFree);
		}
	};

	C2paFFI::C2paSettings* const Settings = C2paFFI::c2pa_settings_new();
	if (!Settings)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create C2PA settings. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}
	// c2pa_context_builder_set_settings clones what it is given, so these stay ours to free on every path.
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Settings); };

	// Values are JSON fragments, so the list of labels is a bare array literal rather than a quoted string.
	//
	// The thumbnail is in the list because the library builds that assertion itself and hardcodes it as gathered, which
	// would leave the picture of the asset disowned by the very signer who produced it.
	//
	// Every label an assertion of ours can carry has to be here, not merely the ones whose attribution we care about.
	//
	// Base labels, not numbered repeats: the library matches this list against the label before the __N suffix, so
	// naming c2pa.ai-disclosure covers every disclosure a manifest holds.
	const FString CreatedAssertionLabels = FString::Printf(TEXT("[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"]"),
		Keys::Unreal::Assertions::AssetInfoLabel, Keys::Unreal::Assertions::EngineLabel,
		Keys::Standard::Assertions::ClaimThumbnailLabel, Keys::Standard::Assertions::AiDisclosureLabel,
		Keys::Standard::Assertions::ExternalReferenceLabel, Keys::Unreal::Assertions::SensitiveDataLabel
		);
	const auto CreatedAssertionLabelsUtf8 = StringCast<UTF8CHAR>(*CreatedAssertionLabels);

	if (!SetValue(*Settings, GenerateArchiveSettingPath, EnabledValue)
		|| !SetValue(*Settings, VerifyAfterReadingSettingPath, bInVerifyAfterReading ? EnabledValue : DisabledValue)
		|| !SetValue(*Settings, VerifyAfterSignSettingPath, InContextSettings.bVerifyAfterSign ? EnabledValue : DisabledValue)
		|| !SetValue(*Settings, CreatedAssertionLabelsSettingPath, reinterpret_cast<const char*>(CreatedAssertionLabelsUtf8.Get()))
		|| !SetValue(*Settings, VerifyTrustSettingPath, InContextSettings.bVerifyTrust ? EnabledValue : DisabledValue))
	{
		return nullptr;
	}

	ApplyTrustAnchors(*Settings, InTrustSettings);

	C2paFFI::C2paContextBuilder* const ContextBuilder = C2paFFI::c2pa_context_builder_new();
	if (!ContextBuilder)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA context builder. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	if (C2paFFI::c2pa_context_builder_set_settings(ContextBuilder, Settings) != SuccessCode)
	{
		// A failed set leaves the builder valid rather than consuming it, so it is still ours to release.
		C2paFFI::c2pa_free(ContextBuilder);
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not apply the settings to a C2PA context builder. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	if (InSigner)
	{
		// The context builder takes the signer whether or not it accepts it, so InSigner must never be freed past here.
		SignerToFree = nullptr;
		if (C2paFFI::c2pa_context_builder_set_signer(ContextBuilder, InSigner) != SuccessCode)
		{
			C2paFFI::c2pa_free(ContextBuilder);
			UE_LOGF(LogProvenanceC2PA, Warning, "Could not attach the signer to a C2PA context builder. %ls", *C2paErrorUtils::ConsumeLastError());
			return nullptr;
		}
	}

	// c2pa_context_builder_build consumes the builder, on failure as well, so ContextBuilder must never be freed past here.
	C2paFFI::C2paContext* const Context = C2paFFI::c2pa_context_builder_build(ContextBuilder);
	if (!Context)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not build a C2PA context. %ls", *C2paErrorUtils::ConsumeLastError());
	}

	return Context;
}
}

namespace UE::ProvenanceC2PA::C2paContextUtils
{
C2paFFI::C2paContext* CreateContext()
{
	const FContextSettings& ContextSettings = GetDefault<UProvenanceSettingsGlobalC2PA>()->ContextSettings;
	const FTrustSettings& TrustSettings = GetDefault<UProvenanceSettingsPerUserC2PA>()->TrustSettings;
	return ContextDetail::CreateContext(ContextSettings, TrustSettings, /*bInVerifyAfterReading*/ true, /*InSigner*/ nullptr);
}

C2paFFI::C2paContext* CreateWorkingStoreReadContext()
{
	const FContextSettings& ContextSettings = GetDefault<UProvenanceSettingsGlobalC2PA>()->ContextSettings;
	const FTrustSettings& TrustSettings = GetDefault<UProvenanceSettingsPerUserC2PA>()->TrustSettings;
	return ContextDetail::CreateContext(ContextSettings, TrustSettings, /*bInVerifyAfterReading*/ false, /*InSigner*/ nullptr);
}

C2paFFI::C2paContext* CreateSigningContext(C2paFFI::FC2paSigner* InSigner)
{
	const FContextSettings& ContextSettings = GetDefault<UProvenanceSettingsGlobalC2PA>()->ContextSettings;
	const FTrustSettings& TrustSettings = GetDefault<UProvenanceSettingsPerUserC2PA>()->TrustSettings;
	return ContextDetail::CreateContext(ContextSettings, TrustSettings, /*bInVerifyAfterReading*/ false, InSigner);
}
}

#endif // WITH_C2PA
