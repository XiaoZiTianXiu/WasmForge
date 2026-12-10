// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantFakeToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	FFakeToolset::FFakeToolset(const FString& Name) :
		Name(Name)
	{
	}

	FFakeToolset::~FFakeToolset() = default;

	TFuture<TValueOrError<FString, FString>> FFakeToolset::ExecuteToolInternal(
		const FString& ToolName, const FString& JsonInput,
		UE::ToolsetRegistry::FToolCallContext Context)
	{
		++ToolExecutionCountsByName.FindOrAdd(ToolName);
		LastToolCallContext = MoveTemp(Context);
		TSharedPtr<TPromise<TValueOrError<FString, FString>>> Promise;
		if (!ToolPromises.RemoveAndCopyValue(ToolName, Promise) || !Promise)
		{
			Promise =
				MakeShared<TPromise<TValueOrError<FString, FString>>>(
					MakeFulfilledPromise<TValueOrError<FString, FString>>(
						MakeError(FString(TEXT("Tool not found")))));
		}
		return Promise->GetFuture().Next(
			[this, ToolName = ToolName](const TValueOrError<FString, FString>& Result) ->
				TValueOrError<FString, FString>
			{
				ToolResultsByName.FindOrAdd(ToolName).Add(Result);
				return Result;
			});
	}

	UE::ToolsetRegistry::FToolsetJsonSchema FFakeToolset::GetJsonSchemaInternal() const
	{
		// Not a real schema. Each tool is an object with only a "name" field: the registry reads
		// that field to list the tools and disables a toolset whose schema lists none.
		TArray<TSharedPtr<FJsonValue>> Tools;
		for (const auto& [ToolName, ToolPromise] : ToolPromises)
		{
			TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), GetToolsetName() + TEXT(".") + ToolName);
			Tools.Add(MakeShared<FJsonValueObject>(Tool));
		}

		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("name"), GetToolsetName());
		Schema->SetArrayField(TEXT("tools"), Tools);
		return UE::ToolsetRegistry::FToolsetJsonSchema(Schema);
	}

	FString FFakeToolset::GetToolsetName() const
	{
		return Name;
	}

	FString FFakeToolset::GetToolsetVersion() const
	{
		return TEXT("1.0");
	}

	FString FFakeToolset::GetToolsetDescription() const
	{
		return TEXT("Fake Toolset for testing.");
	}

	TSharedPtr<TPromise<TValueOrError<FString, FString>>> FFakeToolset::AddFakeToolCall(
		const FString& ToolName,
		TPromise<TValueOrError<FString, FString>>&& Promise)
	{
		return ToolPromises.Add(
			ToolName, MakeShared<TPromise<TValueOrError<FString, FString>>>(MoveTemp(Promise)));
	}
}

#endif
