// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveReferenceJsonUtilsC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Misc/AssertionMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Base64.h"
#include "PlatformCryptoContextIncludes.h"
#include "Provenance/Payload/StructPayloadUtils.h"
#include "Provenance/Payload/UnrealCustomDataC2PA.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::SensitiveReferenceJsonUtilsDetail
{
/** Also tells a reader how the record is stored: a prompt as a string, custom data as a blob. */
static const TCHAR* GetDataType(ESensitiveItemKindC2PA InKind)
{
	static_assert(static_cast<int32>(ESensitiveItemKindC2PA::Count) == 2, "ESensitiveItemKindC2PA gained a value; give it a data type below.");
	switch (InKind)
	{
	case ESensitiveItemKindC2PA::Prompt: return Keys::Standard::Assertions::PromptDataType;
	case ESensitiveItemKindC2PA::CustomData: return Keys::Unreal::Sensitive::CustomDataType;
	default: checkNoEntry(); return TEXT("");
	}
}

static TSharedRef<FJsonObject> MakeLocation(const FSensitiveReferenceC2PA& InReference)
{
	TArray<TSharedPtr<FJsonValue>> HashValues;
	HashValues.Reserve(InReference.Hash.Num());
	for (const uint8 Byte : InReference.Hash)
	{
		HashValues.Add(MakeShared<FJsonValueNumber>(Byte));
	}

	const TSharedRef<FJsonObject> DataType = MakeShared<FJsonObject>();
	DataType->SetStringField(TEXT("type"), GetDataType(InReference.Kind));

	const TSharedRef<FJsonObject> Location = MakeShared<FJsonObject>();
	Location->SetStringField(TEXT("url"), InReference.Url.Url);
	Location->SetStringField(TEXT("alg"), InReference.Algorithm);
	Location->SetArrayField(TEXT("hash"), MoveTemp(HashValues));
	Location->SetStringField(TEXT("dc:format"), Keys::Unreal::Sensitive::RecordFormat);
	Location->SetArrayField(TEXT("data_types"), { MakeShared<FJsonValueObject>(DataType) });
	return Location;
}

static TOptional<ESensitiveItemKindC2PA> ReadKind(const FJsonObject& InLocation)
{
	const TArray<TSharedPtr<FJsonValue>>* DataTypes = nullptr;
	if (!InLocation.TryGetArrayField(TEXT("data_types"), DataTypes))
	{
		return {};
	}

	for (const TSharedPtr<FJsonValue>& DataType : *DataTypes)
	{
		const TSharedPtr<FJsonObject>* DataTypeObject = nullptr;
		FString Type;
		if (!DataType || !DataType->TryGetObject(DataTypeObject) || !(*DataTypeObject)->TryGetStringField(TEXT("type"), Type))
		{
			continue;
		}

		if (Type.Equals(Keys::Standard::Assertions::PromptDataType, ESearchCase::CaseSensitive))
		{
			return ESensitiveItemKindC2PA::Prompt;
		}

		if (Type.Equals(Keys::Unreal::Sensitive::CustomDataType, ESearchCase::CaseSensitive))
		{
			return ESensitiveItemKindC2PA::CustomData;
		}
	}

	return {};
}

/** The reader reports the hash as base64, whichever form it was written in. The array form it is written in is read too. */
static TOptional<TArray<uint8>> ReadHash(const FJsonObject& InLocation)
{
	TArray<uint8> Hash;
	FString Base64;
	if (InLocation.TryGetStringField(TEXT("hash"), Base64))
	{
		if (!FBase64::Decode(Base64, Hash))
		{
			return {};
		}

		return Hash;
	}

	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!InLocation.TryGetArrayField(TEXT("hash"), Values))
	{
		return {};
	}

	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		// Read as a double: reading an int32 would accept 12.7 as 12.
		double Number = 0.0;
		const bool bIsByte = Value
			&& Value->TryGetNumber(Number)
			&& Number == FMath::FloorToDouble(Number)
			&& Number >= 0.0
			&& Number <= MAX_uint8;
		if (!bIsByte)
		{
			return {};
		}

		Hash.Add(static_cast<uint8>(Number));
	}

	return Hash;
}

/** @return Whether InHash can be what InAlgorithm produces. Only the length of SHA-256 is known. */
static bool HasExpectedLength(const TArray<uint8>& InHash, const FString& InAlgorithm)
{
	const bool bIsSha256 = InAlgorithm.Equals(Keys::Standard::Assertions::Sha256Algorithm, ESearchCase::CaseSensitive);
	return !bIsSha256 || InHash.Num() == FSHA256Hasher::OutputByteLength;
}

/** @return The identifier the metadata of a custom data reference names, or empty if it names none. */
static FString ReadCustomDataId(const FJsonObject& InReferenceData)
{
	const TSharedPtr<FJsonObject>* MetaData = nullptr;
	FString Id;
	if (InReferenceData.TryGetObjectField(TEXT("metadata"), MetaData))
	{
		(*MetaData)->TryGetStringField(Keys::Unreal::CustomData::CustomDataIdMetaDataKey, Id);
	}

	return Id;
}

/** @return Unset for an external reference that does not point at a sensitive record, and for a malformed one, logging the latter. */
static TOptional<FSensitiveReferenceC2PA> ReadReferenceData(const FJsonObject& InReferenceData)
{
	const TSharedPtr<FJsonObject>* Location = nullptr;
	FString Format;
	if (!InReferenceData.TryGetObjectField(TEXT("location"), Location)
		|| !(*Location)->TryGetStringField(TEXT("dc:format"), Format)
		|| !Format.Equals(Keys::Unreal::Sensitive::RecordFormat, ESearchCase::CaseSensitive))
	{
		return {};
	}

	const TOptional<ESensitiveItemKindC2PA> Kind = ReadKind(**Location);
	TOptional<TArray<uint8>> Hash = ReadHash(**Location);
	FSensitiveReferenceC2PA Reference;
	const bool bIsComplete = Kind
		&& Hash
		&& (*Location)->TryGetStringField(TEXT("url"), Reference.Url.Url)
		&& !Reference.Url.Url.IsEmpty()
		&& (*Location)->TryGetStringField(TEXT("alg"), Reference.Algorithm)
		&& HasExpectedLength(*Hash, Reference.Algorithm);
	if (!bIsComplete)
	{
		UE_LOGF(LogProvenanceC2PA, Warning,
			"An external reference to sensitive data in this manifest is malformed, so the value it points at cannot be checked."
			);
		return {};
	}

	Reference.Kind = *Kind;
	Reference.Hash = MoveTemp(*Hash);
	Reference.CustomDataId = ReadCustomDataId(InReferenceData);
	if (Reference.Kind == ESensitiveItemKindC2PA::CustomData && Reference.CustomDataId.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning,
			"An external reference to sensitive custom data at '%ls' does not say which identifier the data was recorded under.",
			*Reference.Url.Url
			);
		return {};
	}

	return Reference;
}

/** @param InLabel The joined label, as a link names it. */
static TOptional<FSensitiveReferenceC2PA> FindReference(const FJsonObject& InManifest, const FString& InLabel)
{
	const TSharedPtr<FJsonObject> Assertion = WorkingStoreJsonUtils::FindAssertion(InManifest, InLabel);
	const TSharedPtr<FJsonObject>* Data = nullptr;
	if (!Assertion || !Assertion->TryGetObjectField(TEXT("data"), Data))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Sensitive data is linked to '%ls', which this manifest does not hold.", *InLabel);
		return {};
	}

	return ReadReferenceData(**Data);
}
}

namespace UE::ProvenanceC2PA::SensitiveReferenceJsonUtils
{
FString MakeReferenceLabel(FSensitiveReferenceIndexC2PA InIndex)
{
	check(InIndex.IsValid());
	return InIndex.Value == 0
		? FString(Keys::Standard::Assertions::ExternalReferenceLabel)
		: FString::Printf(TEXT("%s__%d"), Keys::Standard::Assertions::ExternalReferenceLabel, InIndex.Value);
}

TSharedRef<FJsonObject> MakeReferenceData(const FSensitiveReferenceC2PA& InReference)
{
	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetObjectField(TEXT("location"), SensitiveReferenceJsonUtilsDetail::MakeLocation(InReference));

	if (InReference.Kind == ESensitiveItemKindC2PA::CustomData)
	{
		const TSharedRef<FJsonObject> MetaData = MakeShared<FJsonObject>();
		MetaData->SetStringField(Keys::Unreal::CustomData::CustomDataIdMetaDataKey, InReference.CustomDataId);
		Data->SetObjectField(TEXT("metadata"), MetaData);
	}

	return Data;
}

TSharedRef<FJsonObject> MakeContextDataJson(const FInstancedStruct& InContextData)
{
	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetNumberField(Keys::Unreal::Assertions::SensitiveDataFormatVersionField, Keys::Unreal::Assertions::SensitiveDataFormatVersion);
	Data->SetStringField(Keys::Unreal::Assertions::SensitiveContextDataField, StructPayloadUtils::ExportToText(InContextData));
	return Data;
}

TArray<FSensitiveReferenceC2PA> ReadReferences(const FJsonObject& InManifest)
{
	const FStringView Label = Keys::Standard::Assertions::ExternalReferenceLabel;
	const TArray<TSharedPtr<FJsonObject>> Bodies = WorkingStoreJsonUtils::FindAssertionBodies(InManifest, Label);

	TArray<FSensitiveReferenceC2PA> References;
	for (const TSharedPtr<FJsonObject>& Data : Bodies)
	{
		TOptional<FSensitiveReferenceC2PA> Reference = SensitiveReferenceJsonUtilsDetail::ReadReferenceData(*Data);
		if (Reference)
		{
			References.Add(MoveTemp(*Reference));
		}
	}

	return References;
}

FInstancedStruct ReadContextData(const FJsonObject& InManifest)
{
	using namespace Keys::Unreal::Assertions;

	const TSharedPtr<FJsonObject> Assertion = WorkingStoreJsonUtils::FindAssertion(InManifest, SensitiveDataLabel);
	const TSharedPtr<FJsonObject>* Data = nullptr;
	FString ContextDataText;
	if (!Assertion
		|| !Assertion->TryGetObjectField(TEXT("data"), Data)
		|| !(*Data)->TryGetStringField(SensitiveContextDataField, ContextDataText))
	{
		return FInstancedStruct();
	}

	int32 FormatVersion = 0;
	(*Data)->TryGetNumberField(SensitiveDataFormatVersionField, FormatVersion);
	if (FormatVersion != SensitiveDataFormatVersion)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This manifest records where its sensitive data is stored in format %d, which this build does not read.",
			FormatVersion
			);
		return FInstancedStruct();
	}

	FInstancedStruct ContextData;
	if (!StructPayloadUtils::ImportFromText(ContextDataText, ContextData))
	{
		return FInstancedStruct();
	}

	return ContextData;
}

TMap<FString, AssetProvenance::Sensitivity::FSensitiveURL> ReadCustomDataUrls(const FJsonObject& InManifest, const FJsonObject& InOwner)
{
	TMap<FString, AssetProvenance::Sensitivity::FSensitiveURL> Urls;
	for (const FString& Label : UnrealCustomData::ReadSensitiveDataLink(InOwner))
	{
		const TOptional<FSensitiveReferenceC2PA> Reference = SensitiveReferenceJsonUtilsDetail::FindReference(InManifest, Label);
		if (Reference && Reference->Kind == ESensitiveItemKindC2PA::CustomData)
		{
			Urls.Add(Reference->CustomDataId, Reference->Url);
		}
	}

	return Urls;
}

TOptional<AssetProvenance::Sensitivity::FSensitiveURL> ReadPromptUrl(const FJsonObject& InManifest, const FJsonObject& InPromptIngredient)
{
	const TSharedPtr<FJsonObject>* MetaData = nullptr;
	if (!InPromptIngredient.TryGetObjectField(TEXT("metadata"), MetaData))
	{
		return {};
	}

	for (const FString& Label : UnrealCustomData::ReadSensitiveDataLink(**MetaData))
	{
		const TOptional<FSensitiveReferenceC2PA> Reference = SensitiveReferenceJsonUtilsDetail::FindReference(InManifest, Label);
		if (Reference && Reference->Kind == ESensitiveItemKindC2PA::Prompt)
		{
			return Reference->Url;
		}
	}

	return {};
}
}

#endif // WITH_C2PA
