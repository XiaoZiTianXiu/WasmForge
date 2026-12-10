// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WEAsyncResult.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "UObject/Class.h"
#include "UObject/UObjectBaseUtility.h"
#include "WELog.h"
#include "WETypes.h"

void UWidgetExecutorAsyncResult::WatchForCancellation(const TCHAR* InToolName, TFunction<void()> InOnCancel)
{
	// The action may have resolved synchronously.
	if (bIsComplete || CancellationTickerHandle.IsValid())
	{
		return;
	}

	ToolName = InToolName;
	OnCancel = MoveTemp(InOnCancel);
	// Every tick: an action can send its input on the very next frame, so a slower poll would cancel it too late.
	CancellationTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this,
		&UWidgetExecutorAsyncResult::TickCancellation));
}

void UWidgetExecutorAsyncResult::CompleteWithStruct(const void* Response)
{
	const UScriptStruct* ResponseStruct = GetResponseStruct();
	const TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	if (!FJsonObjectConverter::UStructToJsonObject(ResponseStruct, Response, JsonObject))
	{
		UE_LOGF(LogWidgetExecutor, Warning, "Failed to serialize %ls, so the tool returns an incomplete result.", *GetNameSafe(ResponseStruct));
	}
	SetValue(MakeShared<FJsonValueObject>(JsonObject));
}

bool UWidgetExecutorAsyncResult::TickCancellation(float /*DeltaTime*/)
{
	if (bIsComplete)
	{
		OnCancel.Reset();
		CancellationTickerHandle.Reset();
		return false;
	}

	if (!IsCanceled())
	{
		return true;
	}

	/**
	 * The action is dropped first, releasing what it holds, so whoever hears of the cancellation finds input as the
	 * action left it. Its delegate held the strong reference keeping 'this' alive, which a running member survives.
	 */
	if (OnCancel)
	{
		OnCancel();
	}
	SetError(FString::Printf(TEXT("The %s call was cancelled."), ToolName));
	UE_LOGF(LogWidgetExecutor, Log, "Tool call cancelled: %ls was dropped, and anything it still held was released.", ToolName);

	OnCancel.Reset();
	CancellationTickerHandle.Reset();
	return false;
}

TSharedRef<FJsonObject> UWidgetExecutorAsyncResult::MakeJsonSchema() const
{
	const UScriptStruct* ResponseStruct = GetResponseStruct();
	const TSharedPtr<FJsonObject> Schema = ResponseStruct ? FJsonSchemaGenerator::UStructToJsonSchemaObject(ResponseStruct) : nullptr;
	if (!Schema.IsValid())
	{
		UE_LOGF(LogWidgetExecutor, Warning, "Failed to generate the JSON schema from %ls.", *GetNameSafe(ResponseStruct));
		return MakeShared<FJsonObject>();
	}
	return Schema.ToSharedRef();
}

void UWidgetExecutorSelectOptionAsyncResult::Complete(const FWidgetExecutorSelectOptionResponse& Response)
{
	CompleteWithStruct(&Response);
}

const UScriptStruct* UWidgetExecutorSelectOptionAsyncResult::GetResponseStruct() const
{
	return FWidgetExecutorSelectOptionResponse::StaticStruct();
}

void UWidgetExecutorInputAsyncResult::Complete(const FWidgetExecutorInputResponse& Response)
{
	CompleteWithStruct(&Response);
}

const UScriptStruct* UWidgetExecutorInputAsyncResult::GetResponseStruct() const
{
	return FWidgetExecutorInputResponse::StaticStruct();
}

void UWidgetExecutorPointerAsyncResult::Complete(const FWidgetExecutorPointerResponse& Response)
{
	CompleteWithStruct(&Response);
}

const UScriptStruct* UWidgetExecutorPointerAsyncResult::GetResponseStruct() const
{
	return FWidgetExecutorPointerResponse::StaticStruct();
}
