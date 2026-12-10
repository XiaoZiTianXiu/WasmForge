// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Async/Future.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"

#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/Toolset.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{

class FFakeToolset : public UE::ToolsetRegistry::FToolset
{
public:
	static const inline FString SUCCESSFUL_RESULT = FString(TEXT(R"({"result": "success"})"));

	FFakeToolset(const FString& Name);
	virtual ~FFakeToolset();

	TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
		const FString& ToolName, const FString& JsonInput,
		UE::ToolsetRegistry::FToolCallContext Context) override;

	UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override;

	FString GetToolsetName() const override;

	FString GetToolsetVersion() const override;
	FString GetToolsetDescription() const override;

	TSharedPtr<TPromise<TValueOrError<FString, FString>>> AddFakeToolCall(
		const FString& ToolName,
		TPromise<TValueOrError<FString, FString>>&& Promise =
			TPromise<TValueOrError<FString, FString>>());

public:
	// Tool results by tool name.
	TMap<FString, TArray<TValueOrError<FString, FString>>> ToolResultsByName;
	TMap<FString, int32> ToolExecutionCountsByName;

	// The context handed to the most recent ExecuteToolInternal call, so a test can assert what the
	// dispatch path passed down.
	UE::ToolsetRegistry::FToolCallContext LastToolCallContext;

private:
	FString Name;
	TMap<FString, TSharedPtr<TPromise<TValueOrError<FString, FString>>>> ToolPromises;
};

}

#endif
