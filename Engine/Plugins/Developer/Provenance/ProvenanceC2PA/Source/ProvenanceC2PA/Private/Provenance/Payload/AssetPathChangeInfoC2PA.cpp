// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Payload/AssetPathChangeInfoC2PA.h"

#include "Provenance/Data/Unreal/UnrealAssetInfo.h"

#if WITH_C2PA
#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/UnrealString.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Actions/ActionUtilsC2PA.h"
#include "Provenance/Payload/StructPayloadUtils.h"
#include "Serialization/JsonWriter.h"
#endif // WITH_C2PA

#if WITH_C2PA
namespace UE::ProvenanceC2PA::AssetPathChangeDetail
{
static FString MakeActionJson(const FSoftObjectPath& InNewAssetPath)
{
	FAssetPathChangeInfoC2PA Payload;
	Payload.AssetPath = InNewAssetPath;

	FString ActionJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ActionJson);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("action"), Keys::Unreal::Actions::AssetPathChangedActionName);
	// The specification calls a description "important for custom actions", and it is the only thing that makes this one
	// mean anything to a viewer that has never heard of Unreal.
	Writer->WriteValue(TEXT("description"), TEXT("The Unreal asset's object path is no longer the one this manifest recorded."));
	Writer->WriteObjectStart(TEXT("parameters"));
	Writer->WriteValue(Keys::Unreal::CustomData::DataParameter, StructPayloadUtils::ExportToText(Payload));
	Writer->WriteObjectEnd();
	Writer->WriteObjectEnd();
	Writer->Close();
	return ActionJson;
}
}
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::AssetPathChange
{
#if WITH_C2PA
bool HasAssetPathChanged(const AssetProvenance::FUnrealAssetInfo& InRecorded, const AssetProvenance::FUnrealAssetInfo& InNew)
{
	return !InRecorded.AssetPath.IsNull() && InRecorded.AssetPath != InNew.AssetPath;
}

bool AddAssetPathChangedAction(C2paFFI::FC2paBuilder& InBuilder, const FSoftObjectPath& InNewAssetPath)
{
	const FString ActionJson = AssetPathChangeDetail::MakeActionJson(InNewAssetPath);
	return ActionUtils::AddAction(InBuilder, ActionJson, TEXT("that the asset's path changed"));
}
#endif // WITH_C2PA
}
