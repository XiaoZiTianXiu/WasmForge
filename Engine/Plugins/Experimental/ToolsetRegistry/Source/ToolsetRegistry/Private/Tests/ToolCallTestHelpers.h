// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Templates/ValueOrError.h"
#include "ToolsetRegistry/FunctionLibraryToolset.h"
#include "ToolsetRegistry/ManifestBaker.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/ObjectFunctionToolCall.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"
#include "ToolsetRegistry/ValueOrErrorFuture.h"

#if WITH_EDITOR
namespace UE::ToolsetRegistry::TestHelpers
{
	// Walks a dotted path of nested JSON object fields (e.g. inputSchema.properties.testEnum),
	// asserting each step exists along the way. Returns the final object, or an invalid pointer
	// if any step is missing.
	inline TSharedPtr<FJsonObject> TestHasObjectField(
		FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema,
		const FString& RootObjectName, const TArrayView<FString>& FieldPath)
	{
		const TSharedPtr<FJsonObject>* MaybeObjectField = nullptr;
		TSharedPtr<FJsonObject> OutputObject;
		verify(FieldPath.Num() > 0);
		const FString& FieldName = FieldPath[0];
		FString ParentName =
			FieldPath.Num() > 1
			? FString::Printf(TEXT("%s.%s"), *RootObjectName, *FieldName)
			: RootObjectName;
		if (Schema.IsValid() &&
			Test.TestTrue(
				FString::Printf(TEXT("%s has field %s"), *ParentName, *FieldName),
				Schema->TryGetObjectField(*FieldName, MaybeObjectField) &&
				MaybeObjectField && MaybeObjectField->IsValid()) &&
			MaybeObjectField)
		{
			OutputObject =
				FieldPath.Num() > 1
				? TestHasObjectField(
					Test, *MaybeObjectField, ParentName, FieldPath.Right(FieldPath.Num() - 1))
				: *MaybeObjectField;
		}
		return OutputObject;
	}


	// Bake a per-tool entry directly from a UFunction lookup on Class. Skips the AICallable
	// filter (test fixtures aren't required to be UToolsetDefinition subclasses).
	inline FToolsetToolManifestEntry BakeToolEntry(UClass* Class, FName FunctionName)
	{
		if (UFunction* Function = Class->FindFunctionByName(FunctionName))
		{
			return BakeEntryForToolFunction(Function);
		}
		return FToolsetToolManifestEntry{};
	}

	// Minimal FToolset that holds a baked manifest entry without requiring its backing class
	// to be a UToolsetDefinition. Lets converter tests register an entry against the live
	// singleton so IsBakedParamNullable can resolve to it the same way it does for production
	// toolsets. ExecuteToolInternal is never invoked because tests call FObjectFunctionToolCall
	// directly; if anyone routes through ExecuteTool by mistake it returns an error.
	class FTestToolset : public FToolset
	{
	public:
		FTestToolset(UClass* InClass, FToolsetManifestEntry&& InEntry)
			: Entry(MoveTemp(InEntry))
		{
			ToolsetName = FFunctionLibraryToolset::GetToolsetClassName(InClass);

			// SetNameFilters disables a toolset whose schema lists no tool, so the entry needs the
			// toolset-level schema BakeEntryForToolsetClass would have assembled from its tools.
			TArray<TSharedPtr<FJsonValue>> ToolSchemas;
			for (const TPair<FName, FToolsetToolManifestEntry>& Tool : Entry.Tools)
			{
				if (const TSharedPtr<FJsonObject> ToolSchema = Tool.Value.JsonSchema.Get().GetJsonObject())
				{
					ToolSchemas.Add(MakeShared<FJsonValueObject>(ToolSchema));
				}
			}
			TSharedRef<FJsonObject> ToolsetSchema = MakeShared<FJsonObject>();
			ToolsetSchema->SetStringField(TEXT("name"), ToolsetName);
			ToolsetSchema->SetStringField(TEXT("description"), Entry.Description);
			ToolsetSchema->SetArrayField(TEXT("tools"), ToolSchemas);
			Entry.JsonSchema.Set(FToolsetJsonSchema(ToolsetSchema));
		}

		virtual FString GetToolsetName() const override { return ToolsetName; }
		virtual FString GetToolsetVersion() const override { return TEXT("1.0"); }
		virtual FString GetToolsetDescription() const override { return Entry.Description; }

	protected:
		virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString&, const FString&, FToolCallContext) override
		{
			return Internal::FStringValueOrErrorFuture::MakeError(
				TEXT("FTestToolset::ExecuteToolInternal is not used; call FObjectFunctionToolCall::Execute directly"));
		}
		virtual FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			return Entry.JsonSchema.Get();
		}

		virtual const FToolsetManifestEntry* GetManifestEntry() const override
		{
			return &Entry;
		}

	private:
		FToolsetManifestEntry Entry;
		FString ToolsetName;
	};

	// Helper to execute a tool call for parameter validation. Instantiates a tool call script
	// exception handler to capture errors raised during parameter validation before invoking
	// the function. Registers a synthetic FTestToolset with the registry for the duration of
	// the call so IsBakedParamNullable (used by converters for null-validation) can resolve to
	// the freshly-baked entry.
	inline FJsonValueOrError ExecuteToolCallWithJson(
		UObject* TestObject,
		const FString& FunctionName,
		const FString& InputJson)
	{
		check(TestObject);
		UFunction* Function = TestObject->GetClass()->FindFunctionByName(*FunctionName);
		if (!Function)
		{
			return MakeError(FString(TEXT("Function not found")));
		}

		FToolsetToolManifestEntry ToolEntry =
			BakeToolEntry(TestObject->GetClass(), Function->GetFName());

		// Wrap the baked tool entry in a synthetic toolset and register it so converters can
		// resolve baked param data via the standard registry-walk path during the call.
		FToolsetManifestEntry FullEntry;
		FullEntry.Tools.Add(Function->GetFName(), ToolEntry);
		TSharedPtr<FTestToolset> Synthetic =
			MakeShared<FTestToolset>(TestObject->GetClass(), MoveTemp(FullEntry));

		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		const bool bRegistered = Registry != nullptr && Registry->RegisterToolset(Synthetic);
		if (!bRegistered || !Synthetic->IsEnabled())
		{
			// IsBakedParamNullable asserts when Find cannot return the toolset, so fail the spec here instead.
			if (bRegistered)
			{
				Registry->UnregisterToolset(Synthetic);
			}
			return MakeError(FString::Printf(
				TEXT("Test toolset '%s' is %s in the registry"),
				*Synthetic->GetToolsetName(), bRegistered ? TEXT("disabled") : TEXT("not registered")));
		}

		auto ToolCall = MakeShared<FObjectFunctionToolCall>(TestObject, Function, ToolEntry);
		TSharedPtr<FToolCallExceptionHandler> ExceptionHandler =
			MakeShared<FToolCallExceptionHandler>();

		TFuture<FJsonValueOrError> ResultFuture = ToolCall->Execute(
			FObjectFunctionToolCall::FFunctionInputParamsJson(
				TInPlaceType<FString>(), InputJson),
			ExceptionHandler);

		FJsonValueOrError Result = ResultFuture.Get();
		Registry->UnregisterToolset(Synthetic);
		return Result;
	}
}
#endif // WITH_EDITOR
