// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Payload/ActionCustomDataUtils.h"

#include "LogProvenanceC2PA.h"
#include "Misc/OutputDeviceNull.h"
#include "Provenance/Payload/StructPayloadUtils.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::ActionCustomData
{
FString ToPayloadText(const FInstancedStruct& InData)
{
	return StructPayloadUtils::ExportToText(InData);
}

TOptional<FInstancedStruct> FromPayloadText(const FString& InText, const FString& InIdentifier)
{
	// Imported here rather than through StructPayloadUtils::ImportFromText, which logs the parse errors. Those quote the
	// text, and custom data can be sensitive. The log ends up in crash reports, bug reports and support requests, so
	// sensitive data must not reach it: a failure is reported by identifier only.
	FInstancedStruct Data;
	FOutputDeviceNull IgnoredErrors;
	const UScriptStruct* const Struct = FInstancedStruct::StaticStruct();
	if (!Struct->ImportText(*InText, &Data, /*OwnerObject*/ nullptr, PPF_None, &IgnoredErrors, Struct->GetName()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The data recorded as '%ls' could not be read.", *InIdentifier);
		return {};
	}

	if (!Data.IsValid())
	{
		// Expected when data a plugin recorded is read by a build without that plugin: the text names a struct nothing
		// here can resolve. Reported rather than guessed at, since a partial read of an unknown struct would be
		// indistinguishable from a complete one.
		UE_LOGF(LogProvenanceC2PA, Warning, "The data recorded as '%ls' names a struct this build does not have.", *InIdentifier);
		return {};
	}

	return MoveTemp(Data);
}

TMap<FString, FString> ToPayloadTexts(const TMap<FString, FInstancedStruct>& InCustomData)
{
	TMap<FString, FString> Texts;
	Texts.Reserve(InCustomData.Num());
	for (const TPair<FString, FInstancedStruct>& Entry : InCustomData)
	{
		if (!Entry.Value.IsValid())
		{
			// An action holding one of these is refused before it reaches here, so this is for an ingredient, whose custom
			// data the caller fills in directly. Dropped rather than exported: the text would name no struct, and reading
			// it back later is indistinguishable from data recorded by a plugin that has since gone.
			UE_LOGF(LogProvenanceC2PA, Warning, "The data identified as '%ls' holds no struct, so there is nothing to record.", *Entry.Key);
			continue;
		}

		Texts.Add(Entry.Key, ToPayloadText(Entry.Value));
	}

	return Texts;
}

TMap<FString, FInstancedStruct> FromPayloadTexts(const TMap<FString, FString>& InCustomData)
{
	TMap<FString, FInstancedStruct> Structs;
	Structs.Reserve(InCustomData.Num());
	for (const TPair<FString, FString>& Entry : InCustomData)
	{
		TOptional<FInstancedStruct> Data = FromPayloadText(Entry.Value, Entry.Key);
		if (Data)
		{
			Structs.Add(Entry.Key, MoveTemp(*Data));
		}
	}

	return Structs;
}
}
