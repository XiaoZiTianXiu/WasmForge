// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Assertions/UnrealAssetInfoUtils.h"

#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Misc/PackageName.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Payload/StructPayloadUtils.h"

namespace UE::ProvenanceC2PA::UnrealAssetInfoDetail
{
/** What an Unreal asset's file is called, which is what the title is built to look like. */
constexpr const TCHAR* PackageExtension = TEXT(".uasset");
}

namespace UE::ProvenanceC2PA::UnrealAssetInfoUtils
{
FString MakeTitle(const AssetProvenance::FUnrealAssetInfo& InAssetInfo)
{
	const FString PackageName = InAssetInfo.AssetPath.GetLongPackageName();
	if (PackageName.IsEmpty())
	{
		return FString();
	}

	return FPackageName::GetShortName(PackageName) + UnrealAssetInfoDetail::PackageExtension;
}

TSharedRef<FJsonObject> MakeAssertionData(const AssetProvenance::FUnrealAssetInfo& InAssetInfo)
{
	FUnrealAssetProvenanceInfoC2PA Payload;
	Payload.AssetInfo = InAssetInfo;

	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetStringField(Keys::Unreal::Assertions::StructTextField, StructPayloadUtils::ExportToText(Payload));
	return Data;
}

TOptional<FUnrealAssetProvenanceInfoC2PA> ReadFromManifest(const FJsonObject& InManifest)
{
	const TSharedPtr<FJsonObject> Assertion = WorkingStoreJsonUtils::FindAssertion(InManifest, Keys::Unreal::Assertions::AssetInfoLabel);
	if (!Assertion)
	{
		return {};
	}

	const TSharedPtr<FJsonObject>* Data = nullptr;
	FString PayloadText;
	if (!Assertion->TryGetObjectField(TEXT("data"), Data)
		|| !(*Data)->TryGetStringField(Keys::Unreal::Assertions::StructTextField, PayloadText))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This manifest records which Unreal asset it is about, but carries no readable data for it.");
		return {};
	}

	FUnrealAssetProvenanceInfoC2PA Info;
	if (!StructPayloadUtils::ImportFromText(PayloadText, Info))
	{
		return {};
	}

	return Info;
}
}
