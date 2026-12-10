// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseMarker.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseRegistry.h"
#include "Misc/FileHelper.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase::Marker
{

namespace Private
{
	void ReadConsumers(const FJsonObject& MarkerObject, const FString& MarkerPath, TArray<FKnowledgeBaseConsumerInfo>& OutConsumers)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!MarkerObject.TryGetArrayField(TEXT("consumers"), Values) || Values == nullptr)
		{
			return;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* ConsumerObject = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(ConsumerObject) || ConsumerObject == nullptr || !ConsumerObject->IsValid())
			{
				UE_LOGF(LogKnowledgeBase, Warning, "Marker '%ls' has a consumer that is not an object; skipping it.", *MarkerPath);
				continue;
			}

			FKnowledgeBaseConsumerInfo Consumer;
			if (!(*ConsumerObject)->TryGetStringField(TEXT("tool"), Consumer.Tool) || Consumer.Tool.IsEmpty())
			{
				UE_LOGF(LogKnowledgeBase, Warning, "Marker '%ls' has a consumer with no tool; skipping it.", *MarkerPath);
				continue;
			}

			(*ConsumerObject)->TryGetStringField(TEXT("access"), Consumer.Access);
			(*ConsumerObject)->TryGetStringField(TEXT("purpose"), Consumer.Purpose);
			OutConsumers.Add(MoveTemp(Consumer));
		}
	}
}

bool ReadMarker(const FString& MarkerPath, FMarker& OutMarker)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *MarkerPath))
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Failed to read marker '%ls'.", *MarkerPath);
		return false;
	}

	TSharedPtr<FJsonObject> Object;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Marker '%ls' is not valid JSON; skipping it.", *MarkerPath);
		return false;
	}

	if (!Object->TryGetStringField(TEXT("alias"), OutMarker.Alias) || OutMarker.Alias.IsEmpty())
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Marker '%ls' declares no alias; skipping it.", *MarkerPath);
		return false;
	}

	if (OutMarker.Alias.Len() > FKnowledgeBaseRegistry::MaxAliasLength)
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Marker '%ls' declares an alias longer than %d characters; skipping it.", *MarkerPath, FKnowledgeBaseRegistry::MaxAliasLength);
		return false;
	}

	Object->TryGetStringField(TEXT("description"), OutMarker.Description);
	Private::ReadConsumers(*Object, MarkerPath, OutMarker.Consumers);
	return true;
}

bool WriteMarker(const FString& MarkerPath, const FString& Alias, const FString& Description)
{
	FString Json;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Json);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("alias"), Alias);
	Writer->WriteValue(TEXT("description"), Description);
	Writer->WriteObjectEnd();
	Writer->Close();
	Json.AppendChar(TEXT('\n'));

	return FFileHelper::SaveStringToFile(Json, *MarkerPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

}
