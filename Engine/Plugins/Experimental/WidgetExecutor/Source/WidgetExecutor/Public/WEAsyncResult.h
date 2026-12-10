// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResultJson.h"
#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "WEAsyncResult.generated.h"

class UScriptStruct;
struct FWidgetExecutorInputResponse;
struct FWidgetExecutorPointerResponse;
struct FWidgetExecutorSelectOptionResponse;

/**
 * Async result for a Widget Executor tool that completes over later frames, exactly once, with its response struct
 * serialized to JSON. Schema and value both derive from GetResponseStruct, which the registry reads off the class
 * default object, so each response type needs its own subclass.
 */
UCLASS(Abstract, MinimalAPI)
class UWidgetExecutorAsyncResult : public UAsyncFunctionResultJson
{
	GENERATED_BODY()

public:
	/**
	 * Poll the tool call for cancellation and run OnCancel once if it is, to drop the pending action rather than
	 * send input the caller no longer wants. Polled because FCancellationToken is a bare flag with nothing to
	 * subscribe to. Does nothing once complete.
	 */
	void WatchForCancellation(const TCHAR* InToolName, TFunction<void()> InOnCancel);

protected:
	/** The response struct this result completes with. */
	virtual const UScriptStruct* GetResponseStruct() const PURE_VIRTUAL(UWidgetExecutorAsyncResult::GetResponseStruct, return nullptr;);

	/** Completes with Response, which must point to an instance of GetResponseStruct. */
	void CompleteWithStruct(const void* Response);

	virtual TSharedRef<FJsonObject> MakeJsonSchema() const override;

private:
	bool TickCancellation(float DeltaTime);

	const TCHAR* ToolName = TEXT("");

	/** Drops the pending action. Unset once nothing is left to cancel. */
	TFunction<void()> OnCancel;

	FTSTicker::FDelegateHandle CancellationTickerHandle;
};

/** Async result for UWidgetExecutorSubsystem::SelectOption. */
UCLASS(MinimalAPI)
class UWidgetExecutorSelectOptionAsyncResult : public UWidgetExecutorAsyncResult
{
	GENERATED_BODY()

public:
	void Complete(const FWidgetExecutorSelectOptionResponse& Response);

protected:
	virtual const UScriptStruct* GetResponseStruct() const override;
};

/** Async result for the UWidgetExecutorSubsystem input tools that complete later: Type and AnalogInput. */
UCLASS(MinimalAPI)
class UWidgetExecutorInputAsyncResult : public UWidgetExecutorAsyncResult
{
	GENERATED_BODY()

public:
	void Complete(const FWidgetExecutorInputResponse& Response);

protected:
	virtual const UScriptStruct* GetResponseStruct() const override;
};

/** Async result for the UWidgetExecutorSubsystem pointer tools that complete later: Drag. */
UCLASS(MinimalAPI)
class UWidgetExecutorPointerAsyncResult : public UWidgetExecutorAsyncResult
{
	GENERATED_BODY()

public:
	void Complete(const FWidgetExecutorPointerResponse& Response);

protected:
	virtual const UScriptStruct* GetResponseStruct() const override;
};
