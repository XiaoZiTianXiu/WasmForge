// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewJson.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::LiveDebugView
{

TSharedRef<FJsonObject> MakeErrorResponse(const FString& Message)
{
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), false);
	Response->SetArrayField(TEXT("errors"), { MakeShared<FJsonValueString>(Message) });
	return Response;
}

FString JsonToString(const FJsonObject& Object, EJsonStyle Style)
{
	FString Output;
	const TSharedRef<FJsonObject> Shared = MakeShared<FJsonObject>(Object);
	if (Style == EJsonStyle::Pretty)
	{
		FJsonSerializer::Serialize(Shared, TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Output));
	}
	else
	{
		FJsonSerializer::Serialize(Shared, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output));
	}
	return Output;
}

bool HasUnsafeJsonNesting(const FString& Json)
{
	// The engine reader doesn't check that a closer matches its opener, so a mismatch can yield a null object value.
	TArray<TCHAR, TInlineAllocator<MaxJsonDepth>> Openers;
	bool bInString = false;
	bool bEscaped = false;
	for (const TCHAR Character : Json)
	{
		if (bInString)
		{
			if (bEscaped)
			{
				bEscaped = false;
			}
			else if (Character == TEXT('\\'))
			{
				bEscaped = true;
			}
			else if (Character == TEXT('"'))
			{
				bInString = false;
			}
		}
		else if (Character == TEXT('"'))
		{
			bInString = true;
		}
		else if (Character == TEXT('{') || Character == TEXT('['))
		{
			if (Openers.Num() >= MaxJsonDepth)
			{
				return true;
			}
			Openers.Add(Character);
		}
		else if (Character == TEXT('}') || Character == TEXT(']'))
		{
			const TCHAR Expected = Character == TEXT('}') ? TEXT('{') : TEXT('[');
			if (Openers.IsEmpty() || Openers.Pop(EAllowShrinking::No) != Expected)
			{
				return true;
			}
		}
	}
	return !Openers.IsEmpty() || bInString;
}

TSharedPtr<FJsonObject> ParseJson(const FString& Json)
{
	if (HasUnsafeJsonNesting(Json))
	{
		return nullptr;
	}
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Object))
	{
		return nullptr;
	}
	return Object;
}

} // namespace UE::LiveDebugView
