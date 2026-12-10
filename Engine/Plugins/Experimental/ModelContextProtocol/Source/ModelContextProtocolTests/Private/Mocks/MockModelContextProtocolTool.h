// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolSession.h"

struct FMockModelContextProtocolTool : IModelContextProtocolTool
{
	FString Name = TEXT("test_mock_tool");
	FString Description = TEXT("A test mock tool for testing");
	TSharedPtr<FJsonObject> InputSchema = IModelContextProtocolTool::GetInputJsonSchema();
	TSharedPtr<FJsonObject> OutputSchema;

	TFunction<FModelContextProtocolToolResult(const TSharedPtr<FJsonObject>&)> RunFunction;
	TFunction<void(const FModelContextProtocolToolRequestId&)> CancelFunction;

	bool bRunCalled = false;
	bool bRunAsyncCalled = false;
	bool bCancelAsyncCalled = false;
	TSharedPtr<FJsonObject> LastRunParams;
	FModelContextProtocolToolRequestId LastRunAsyncRequestId;
	FModelContextProtocolToolRequestId LastCancelledRequestId;

	/** Parks the request in-flight so a test can cancel it while still active; only RunAsync stores a callback, so a request injected straight into ActiveRequests leaves CancelAsync nothing to drive. */
	bool bDeferCompletion = false;

	/** Exercises the tool that completes from inside CancelAsync and must hit HandleToolResult's already-cancelled bail rather than double-write; needs a real tools/call, since it only acts on a request whose RunAsync deferred. */
	bool bCompleteOnCancel = false;

	struct FDeferredCompletion
	{
		FModelContextProtocolToolRequestId RequestId;
		TSharedPtr<FJsonObject> Params;
		FResultCallback Completion;
	};

	/** Consumed slots stay in place so tests can complete invocations by dispatch order, including calls that reuse a client id. */
	TArray<FDeferredCompletion> DeferredCompletions;

	bool ShouldDefer() const { return bDeferCompletion || bCompleteOnCancel; }

	/** Index counts deferred calls, not RunAsync calls; the callable and params are held locally so a re-entrant RunAsync that reallocates the array cannot destroy them mid-call. */
	void CompleteDeferredByOrder(int32 Index)
	{
		if (DeferredCompletions.IsValidIndex(Index) && DeferredCompletions[Index].Completion)
		{
			const TSharedPtr<FJsonObject> Params = DeferredCompletions[Index].Params;
			const FResultCallback Completion = MoveTemp(DeferredCompletions[Index].Completion);
			DeferredCompletions[Index].Completion = nullptr;
			Completion(Run(Params));
		}
	}

	void CompleteAllDeferred()
	{
		for (int32 Index = 0; Index < DeferredCompletions.Num(); ++Index)
		{
			CompleteDeferredByOrder(Index);
		}
	}

	virtual FString GetName() const override { return Name; }
	virtual FString GetDescription() const override { return Description; }
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override { return InputSchema; }
	virtual TSharedPtr<FJsonObject> GetOutputJsonSchema() const override { return OutputSchema; }

	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
	{
		bRunCalled = true;
		LastRunParams = Params;
		if (RunFunction)
		{
			return RunFunction(Params);
		}
		return UE::ModelContextProtocol::MakeTextResult(TEXT("mock result"));
	}

	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete) override
	{
		bRunAsyncCalled = true;
		LastRunAsyncRequestId = RequestId;
		if (ShouldDefer())
		{
			DeferredCompletions.Add(FDeferredCompletion{RequestId, Params, OnComplete});
			return;
		}
		IModelContextProtocolTool::RunAsync(RequestId, Params, OnComplete);
	}

	virtual void CancelAsync(const FModelContextProtocolToolRequestId& RequestId) override
	{
		bCancelAsyncCalled = true;
		LastCancelledRequestId = RequestId;
		if (const TFunction<void(const FModelContextProtocolToolRequestId&)> Callback = CancelFunction)
		{
			Callback(RequestId);
		}

		// Without bCompleteOnCancel this is an async cancel: the slot stays parked so a later CompleteDeferredByOrder can drive the stale completion the server must reject.
		if (!bCompleteOnCancel)
		{
			return;
		}
		for (FDeferredCompletion& Slot : DeferredCompletions)
		{
			if (Slot.RequestId == RequestId && Slot.Completion)
			{
				const TSharedPtr<FJsonObject> Params = Slot.Params;
				const FResultCallback Completion = MoveTemp(Slot.Completion);
				Slot.Completion = nullptr;
				Completion(Run(Params));
				break;
			}
		}
	}

	/** Create a JSON Schema object describing simple tool parameters. */
	static TSharedRef<FJsonObject> MakeTestInputSchema(const TMap<FString, FString>& Properties, const TArray<FString>& RequiredProperties = {})
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));

		TSharedRef<FJsonObject> PropertiesObject = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Property : Properties)
		{
			TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
			PropertyObject->SetStringField(TEXT("type"), Property.Value);
			PropertiesObject->SetObjectField(Property.Key, PropertyObject);
		}
		Schema->SetObjectField(TEXT("properties"), PropertiesObject);

		if (RequiredProperties.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> RequiredArray;
			for (const FString& RequiredProperty : RequiredProperties)
			{
				RequiredArray.Add(MakeShared<FJsonValueString>(RequiredProperty));
			}
			Schema->SetArrayField(TEXT("required"), RequiredArray);
		}

		return Schema;
	}
};
