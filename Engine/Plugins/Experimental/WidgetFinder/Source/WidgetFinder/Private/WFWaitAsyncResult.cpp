// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFWaitAsyncResult.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Internationalization/Internationalization.h"
#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "WFLog.h"
#include "WFSubsystem.h"
#include "WFTypes.h"

#define LOCTEXT_NAMESPACE "WFWaitAsyncResult"

namespace UE::WidgetFinder::Private::WaitAsyncResult
{
	// How often a pending wait checks whether its tool call was cancelled.
	constexpr float CancellationPollIntervalSeconds = 0.5f;
}

void UWidgetFinderWaitAsyncResult::Complete(const FWidgetFinderWaitResponse& Response)
{
	const TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	if (!FJsonObjectConverter::UStructToJsonObject(FWidgetFinderWaitResponse::StaticStruct(), &Response, JsonObject))
	{
		UE_LOGF(LogWidgetFinder, Warning, "Failed to serialize FWidgetFinderWaitResponse, so WaitForQuery returns an incomplete result.");
	}
	SetValue(MakeShared<FJsonValueObject>(JsonObject));
}

void UWidgetFinderWaitAsyncResult::WatchForCancellation(int32 InObserverId)
{
	using namespace UE::WidgetFinder::Private::WaitAsyncResult;

	// The wait may already have completed synchronously.
	if (InObserverId == INDEX_NONE || bIsComplete || CancellationTickerHandle.IsValid())
	{
		return;
	}

	ObserverId = InObserverId;
	CancellationTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UWidgetFinderWaitAsyncResult::TickCancellation),
		CancellationPollIntervalSeconds);
}

bool UWidgetFinderWaitAsyncResult::TickCancellation(float /*DeltaTime*/)
{
	// Already settled, so the observer is gone and there is nothing to unregister.
	if (bIsComplete)
	{
		CancellationTickerHandle.Reset();
		ObserverId = INDEX_NONE;
		return false;
	}

	if (!IsCanceled())
	{
		return true;
	}

	// Unregistering also drops the observer delegate's strong reference to this result.
	static const FText WaitCancelledText = LOCTEXT("WaitCancelled", "The Widget Finder wait was cancelled.");
	SetError(WaitCancelledText.ToString());
	if (UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get())
	{
		Subsystem->UnregisterQueryObserver(ObserverId);
	}

	UE_LOGF(LogWidgetFinder, Warning, "Tool call cancelled: The Widget Finder wait was aborted.");

	ObserverId = INDEX_NONE;
	CancellationTickerHandle.Reset();
	return false;
}

TSharedRef<FJsonObject> UWidgetFinderWaitAsyncResult::MakeJsonSchema() const
{
	// The same struct Complete() serializes, so schema and value share the same fields.
	const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FWidgetFinderWaitResponse::StaticStruct());
	if (!Schema.IsValid())
	{
		UE_LOGF(LogWidgetFinder, Warning, "Failed to generate the WaitForQuery JSON schema from FWidgetFinderWaitResponse.");
		return MakeShared<FJsonObject>();
	}
	return Schema.ToSharedRef();
}

#undef LOCTEXT_NAMESPACE
