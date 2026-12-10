// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Payload/UnrealCustomDataC2PA.h"

#if WITH_C2PA

#include "C2pa/Format/NamespacedKeyUtilsC2PA.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "LogProvenanceC2PA.h"
#include "Misc/CString.h"
#include "Misc/Optional.h"
#include "Provenance/Payload/ActionCustomDataUtils.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::UnrealCustomData
{
void WriteTags(FJsonObject& InOutTarget, TConstArrayView<FName> InTags)
{
	if (InTags.IsEmpty())
	{
		return;
	}

	TArray<TSharedPtr<FJsonValue>> TagValues;
	TagValues.Reserve(InTags.Num());
	for (const FName Tag : InTags)
	{
		TagValues.Add(MakeShared<FJsonValueString>(Tag.ToString()));
	}

	InOutTarget.SetArrayField(Keys::Unreal::CustomData::TagsKey, MoveTemp(TagValues));
}

bool WriteCustomData(FJsonObject& InOutTarget, const TMap<FString, FString>& InCustomData)
{
	for (const TPair<FString, FString>& Entry : InCustomData)
	{
		if (!NamespacedKeyUtils::IsValidLabel(Entry.Key))
		{
			// Cannot happen from anything recorded through the API, which refuses a malformed identifier at the point the
			// caller offers it. Checked again because this is where the key becomes part of a signature, and the library
			// validates nothing about it: a malformed one would be signed exactly as it stands.
			UE_LOGF(LogProvenanceC2PA, Warning, "'%ls' cannot identify data recorded into a manifest. It has to read as one or more names separated by periods, each starting with a letter and made up of letters, digits, underscores and dashes.",
				*Entry.Key);
			return false;
		}

		// Written as it was recorded. Nothing here resolves a struct, so data a departed plugin recorded still reaches
		// the manifest intact, for a build that has that plugin to read.
		const FString Key = Keys::Unreal::CustomData::CustomDataKeyPrefix + Entry.Key;
		InOutTarget.SetStringField(Key, Entry.Value);
	}

	return true;
}

void WriteSensitiveDataLink(FJsonObject& InOutTarget, TConstArrayView<FString> InReferenceLabels)
{
	if (InReferenceLabels.IsEmpty())
	{
		return;
	}

	TArray<TSharedPtr<FJsonValue>> LabelValues;
	LabelValues.Reserve(InReferenceLabels.Num());
	for (const FString& Label : InReferenceLabels)
	{
		LabelValues.Add(MakeShared<FJsonValueString>(Label));
	}

	InOutTarget.SetArrayField(Keys::Unreal::CustomData::SensitiveDataLinkKey, MoveTemp(LabelValues));
}

void ReadTags(const FJsonObject& InSource, TArray<FName>& OutTags)
{
	const TArray<TSharedPtr<FJsonValue>>* TagValues = nullptr;
	if (!InSource.TryGetArrayField(Keys::Unreal::CustomData::TagsKey, TagValues))
	{
		return;
	}

	for (const TSharedPtr<FJsonValue>& TagValue : *TagValues)
	{
		FString Tag;
		if (TagValue && TagValue->TryGetString(Tag))
		{
			OutTags.AddUnique(FName(Tag));
		}
	}
}

void ReadCustomData(const FJsonObject& InSource, TMap<FString, FInstancedStruct>& OutCustomData)
{
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : InSource.Values)
	{
		// A JSON object keys itself by a shared string, which carries none of FString's own searching, so the key is
		// copied out before anything is asked of it.
		const FString Key(Field.Key.ToView());

		// Everything the standard owns, and the payload an Unreal action of fixed shape carries, both belong to whoever
		// wrote them rather than to a caller's custom data. Matched case sensitively, since StartsWith would otherwise
		// ignore case and claim another entity's similarly spelt key as ours.
		if (!Key.StartsWith(Keys::Unreal::CustomData::CustomDataKeyPrefix, ESearchCase::CaseSensitive))
		{
			continue;
		}

		FString PayloadText;
		if (!Field.Value || !Field.Value->TryGetString(PayloadText))
		{
			UE_LOGF(LogProvenanceC2PA, Warning, "The data recorded as '%ls' is not text, so nothing can be read from it.", *Key);
			continue;
		}

		const FString Identifier = Key.RightChop(FCString::Strlen(Keys::Unreal::CustomData::CustomDataKeyPrefix));

		// Skipped rather than failing the whole read: one entry that cannot be read says nothing about the others, and
		// whatever sits beside it is still worth handing back. The reason is already logged.
		TOptional<FInstancedStruct> Data = ActionCustomData::FromPayloadText(PayloadText, Identifier);
		if (!Data)
		{
			continue;
		}

		OutCustomData.Add(Identifier, MoveTemp(*Data));
	}
}

TArray<FString> ReadSensitiveDataLink(const FJsonObject& InSource)
{
	const TArray<TSharedPtr<FJsonValue>>* LabelValues = nullptr;
	if (!InSource.TryGetArrayField(Keys::Unreal::CustomData::SensitiveDataLinkKey, LabelValues))
	{
		return {};
	}

	TArray<FString> Labels;
	Labels.Reserve(LabelValues->Num());
	for (const TSharedPtr<FJsonValue>& LabelValue : *LabelValues)
	{
		FString Label;
		if (LabelValue && LabelValue->TryGetString(Label))
		{
			Labels.Add(MoveTemp(Label));
		}
	}

	return Labels;
}
}

#endif // WITH_C2PA
