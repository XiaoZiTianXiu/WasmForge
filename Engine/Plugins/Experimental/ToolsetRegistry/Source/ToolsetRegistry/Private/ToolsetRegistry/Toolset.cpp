// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/Toolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Internationalization/Regex.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

#include "ToolsetRegistry/NamePatternFilter.h"

namespace UE::ToolsetRegistry
{
	FToolset::FToolset() = default;

	FToolset::~FToolset() = default;

	TFuture<TValueOrError<FString, FString>> FToolset::ExecuteTool(
		const FString& ToolName, const FString& JsonInput, FToolCallContext Context)
	{
		if (!IsEnabled())
		{
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MakeError(FString::Printf(TEXT("Toolset '%s' not found"), *GetToolsetName()))).GetFuture();
		}
		const FString FullToolName = GetToolsetName() + TEXT(".") + ToolName;
		if (!IsToolEnabled(FullToolName))
		{
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MakeError(FString::Printf(TEXT("Tool '%s' not found in toolset '%s'"), *ToolName, *GetToolsetName()))).GetFuture();
		}
		return ExecuteToolInternal(ToolName, JsonInput, MoveTemp(Context));
	}

	bool FToolset::IsEnabled() const
	{
		return bEnabled;
	}

	void FToolset::SetEnabled(bool bInEnabled)
	{
		bEnabled = bInEnabled;
	}

	void FToolset::SetNameFilters(
		const TArray<FString>& BlockPatterns, const TArray<FString>& AllowPatterns)
	{
		// Compile patterns once for use at both toolset and tool level.
		TArray<FRegexPattern> CompiledBlock = Internal::CompilePatterns(BlockPatterns);
		TArray<FRegexPattern> CompiledAllow = Internal::CompilePatterns(AllowPatterns);

		// Apply to the toolset itself.
		SetEnabled(Internal::IsNameAllowed(GetToolsetName(), CompiledBlock, CompiledAllow));

		// Apply to individual tools.
		DisabledTools.Empty();
		
		TArray<FString> ToolNames = ListToolNames();
		if (ToolNames.IsEmpty())
		{
			// Disable the toolset whether the toolset has no tools or a permission provider withholds them all.
			SetEnabled(false);
			return;
		}

		if (BlockPatterns.IsEmpty() && AllowPatterns.IsEmpty())
		{
			return;
		}

		for (const FString& ToolName : ToolNames)
		{
			if (!Internal::IsNameAllowed(ToolName, CompiledBlock, CompiledAllow))
			{
				DisabledTools.Add(ToolName);
			}
		}
		if (DisabledTools.Num() == ToolNames.Num())
		{
			SetEnabled(false);
		}
	}

	bool FToolset::IsToolEnabled(const FString& FullToolName) const
	{
		return IsEnabled() && !DisabledTools.Contains(FullToolName);
	}

	TArray<FString> FToolset::ListToolNames() const
	{
		return GetJsonSchemaInternal().ListToolNames();
	}

	FToolsetJsonSchema FToolset::GetJsonSchema() const
	{
		if (!IsEnabled())
		{
			return FToolsetJsonSchema();
		}

		const FToolsetJsonSchema Schema = GetJsonSchemaInternal();

		if (DisabledTools.IsEmpty())
		{
			return Schema;
		}

		const TSharedPtr<FJsonObject>& Object = Schema.GetJsonObject();
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(TEXT("tools"), Tools))
		{
			return Schema;
		}

		TArray<TSharedPtr<FJsonValue>> FilteredTools;
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			TOptional<FString> ToolName = FToolsetJsonSchema::TryGetToolName(ToolValue);
			if (!ToolName.IsSet() || IsToolEnabled(ToolName.GetValue()))
			{
				FilteredTools.Add(ToolValue);
			}
		}

		if (FilteredTools.Num() == Tools->Num())
		{
			return Schema;
		}

		if (FilteredTools.IsEmpty())
		{
			return FToolsetJsonSchema();
		}

		// Copy rather than mutate: the schema an implementer hands back may be one it keeps.
		TSharedRef<FJsonObject> FilteredObject = MakeShared<FJsonObject>(*Object);
		FilteredObject->SetArrayField(TEXT("tools"), FilteredTools);
		return FToolsetJsonSchema(FilteredObject);
	}

}  // namespace UE::ToolsetRegistry
