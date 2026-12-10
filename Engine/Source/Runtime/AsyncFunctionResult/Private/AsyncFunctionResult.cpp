// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResult.h"

#include "Async/Async.h"
#include "Async/Future.h"
#include "CoreGlobals.h"
#include "Features/IModularFeatures.h"
#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Logging/LogMacros.h"
#include "Misc/AssertionMacros.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Tasks/Task.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include "AsyncFunctionResult/AsyncFunctionResultJsonConverter.h"
#include "AsyncFunctionResultLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AsyncFunctionResult)

DEFINE_LOG_CATEGORY(LogAsyncFunctionResult);

FString UAsyncFunctionResult::ValuePropertyName = TEXT("Value");

namespace UE::AsyncFunctionResult::Private
{
	// Schema/value used when a class has no Value property, meaning it always completes with no
	// value (analogous to a void return).
	TSharedRef<FJsonObject> MakeNullValueJsonSchema()
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("description"), TEXT("Always null"));
		Schema->SetStringField(TEXT("type"), TEXT("null"));
		return Schema;
	}
}

namespace UE::AsyncFunctionResult::Private
{
	// Run a function on the main thread as soon as possible.
	template<typename CallableT>
	auto RunOnMainThread(CallableT&& Callable) ->
		TFuture<decltype(Forward<CallableT>(Callable)())>
	{
		if (IsInGameThread())
		{
			using ReturnT = decltype(Forward<CallableT>(Callable)());
			if constexpr (std::is_void_v<ReturnT>)
			{
				Callable();
				return MakeFulfilledPromise<void>().GetFuture();
			}
			else
			{
				return MakeFulfilledPromise<ReturnT>(Callable()).GetFuture();
			}
		}
		else
		{
			return Async(EAsyncExecution::TaskGraphMainThread, Forward<CallableT>(Callable));
		}
	}
}

bool UAsyncFunctionResult::SetError(const FString& InError)
{
	if (InError.Len() == 0)
	{
		UE_LOGF(
			LogAsyncFunctionResult, Error,
			"Attempted to complete '%ls' with an empty error!",
			*GetClass()->GetName());
		return false;
	}
	return MaybeBroadcastCompletion(
		[this, CopiedError = InError]() mutable -> void
		{
			this->Error = MoveTemp(CopiedError);
		});
}

bool UAsyncFunctionResult::BroadcastOnCompletedIfComplete()
{
	// During exit-time UObject purge this result may already be destroyed (see
	// MaybeBroadcastCompletion for the full rationale), so taking a TStrongObjectPtr would trip
	// check(Index >= 0) in AddRef.
	if (GExitPurge || IsEngineExitRequested())
	{
		return false;
	}

	bool bAlreadyComplete =
		CompletionState.load(std::memory_order_acquire) == ECompletionState::Published;
	if (bAlreadyComplete)
	{
		TStrongObjectPtr<UAsyncFunctionResult> Result(this);
		UE::AsyncFunctionResult::Private::RunOnMainThread(
			[Result = MoveTemp(Result)]() -> void { Result->BroadcastOnCompleted(); });
	}
	return bAlreadyComplete;
}

bool UAsyncFunctionResult::MaybeBroadcastCompletion(TFunction<void()>&& SetFinalState)
{
	// During exit-time UObject purge, this can be reached from a future handler force-completing
	// a still-pending future. The result UObject may already have been destroyed in the same
	// purge pass, so taking a TStrongObjectPtr (which calls UObjectBase::AddRef) would trip
	// check(Index >= 0) in UObjectArray.h. There is also no main-thread pump left to run the
	// deferred broadcast. Skip completion during shutdown.
	if (GExitPurge || IsEngineExitRequested())
	{
		return false;
	}

	ECompletionState Unclaimed = ECompletionState::Unclaimed;
	if (!CompletionState.compare_exchange_strong(
			Unclaimed, ECompletionState::Claimed, std::memory_order_acq_rel))
	{
		UE_LOGF(
			LogAsyncFunctionResult, Error, "Unable to complete '%ls' more than once",
			*GetClass()->GetName());
		return false;
	}
	TStrongObjectPtr<UAsyncFunctionResult> Result(this);
	UE::AsyncFunctionResult::Private::RunOnMainThread(
		[Result = MoveTemp(Result), SetFinalState = MoveTemp(SetFinalState)]() -> void
		{
			SetFinalState();
			Result->BroadcastOnCompleted();
		});
	return true;
}

bool UAsyncFunctionResult::MaybeBroadcastCompletionWithNoValue()
{
	return MaybeBroadcastCompletion([]() -> void {});
}

void UAsyncFunctionResult::BroadcastOnCompleted()
{
	ensureAlways(IsInGameThread());
	bIsComplete = true;
	CompletionState.store(ECompletionState::Published, std::memory_order_release);
	OnCompleted.Broadcast(this);
	OnCompleted.Clear();
}

TSharedPtr<FJsonValue> UAsyncFunctionResult::GetValueAsJson() const
{
	if (!bIsComplete || !Error.IsEmpty())
	{
		return TSharedPtr<FJsonValue>();
	}

	UClass* Class = GetClass();
	check(Class);
	FProperty* Property = Class->FindPropertyByName(*ValuePropertyName);
	if (!Property)
	{
		return MakeShared<FJsonValueNull>();
	}
	// The non-templated FProperty::ContainerVoidPtrToValuePtrInternal() and
	// FProperty::PointerToValuePtr() are not exposed, so manually calculate the offset of
	// the property from the container (UObject) base pointer using the same approach as
	// FProperty::PointerToValuePtr() here.
	const uint8* PropertyValuePointer =
		reinterpret_cast<const uint8*>(this) + Property->GetOffset_ForInternal();

	using namespace UE::AsyncFunctionResult;
	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	const FName FeatureName = IAsyncFunctionResultJsonConverter::GetModularFeatureName();
	if (ModularFeatures.IsModularFeatureAvailable(FeatureName))
	{
		return ModularFeatures.GetModularFeature<IAsyncFunctionResultJsonConverter>(FeatureName)
			.PropertyToJsonData(Property, PropertyValuePointer);
	}
	return FJsonObjectConverter::UPropertyToJsonValue(Property, PropertyValuePointer);
}

FString UAsyncFunctionResult::GetValueAsJsonString() const
{
	if (Error.IsEmpty())
	{
		TSharedPtr<FJsonValue> JsonValue = GetValueAsJson();
		if (JsonValue)
		{
			using FCondensedJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;
			FString Output;
			TSharedRef<FCondensedJsonWriter> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
			FJsonSerializer::Serialize(JsonValue.ToSharedRef(), FString(), Writer);
			return Output;
		}
	}
	return TEXT("");
}

void UAsyncFunctionResult::SetToolCallContext(
	TOptional<UE::AsyncFunctionResult::FAsyncFunctionResultContext> InContext)
{
	check(IsInGameThread());
	if (!InContext.IsSet())
	{
		return;
	}
	if (bContextInstalled.load(std::memory_order_relaxed))
	{
		UE_LOGF(
			LogAsyncFunctionResult, Error,
			"'%ls' already has a context installed, ignoring the second",
			*GetClass()->GetName());
		return;
	}
	Context = MoveTemp(*InContext);
	// Release so a worker that sees the flag set also sees the fields written above it.
	bContextInstalled.store(true, std::memory_order_release);
}

FString UAsyncFunctionResult::GetToolCallId() const
{
	const UE::AsyncFunctionResult::FAsyncFunctionResultContext* InstalledContext = GetToolCallContext();
	return InstalledContext ? InstalledContext->ToolCallId : FString();
}

const UE::AsyncFunctionResult::FAsyncFunctionResultContext* UAsyncFunctionResult::GetToolCallContext() const
{
	return bContextInstalled.load(std::memory_order_acquire) ? &Context : nullptr;
}

UE::AsyncFunctionResult::FCancellationToken UAsyncFunctionResult::GetCancellationToken() const
{
	const UE::AsyncFunctionResult::FAsyncFunctionResultContext* InstalledContext = GetToolCallContext();
	return InstalledContext
		? InstalledContext->CancellationToken
		: UE::AsyncFunctionResult::FCancellationToken();
}

bool UAsyncFunctionResult::IsCanceled() const
{
	const UE::AsyncFunctionResult::FAsyncFunctionResultContext* InstalledContext = GetToolCallContext();
	return InstalledContext
		&& InstalledContext->CancellationToken.IsValid()
		&& InstalledContext->CancellationToken->IsCanceled();
}

bool UAsyncFunctionResult::BeginCaptureStep()
{
	check(IsInGameThread());
	if (CaptureStep.IsValid())
	{
		return false;
	}
	const UE::AsyncFunctionResult::FAsyncFunctionResultContext* InstalledContext = GetToolCallContext();
	if (!InstalledContext)
	{
		UE_LOGF(
			LogAsyncFunctionResult, Warning,
			"'%ls' was asked for a capture step before a tool call context was installed; "
			"the step runs uncaptured",
			*GetClass()->GetName());
		return false;
	}
	CaptureStep = UE::AsyncFunctionResult::BeginCaptureStep(InstalledContext->CaptureBuffer.Get());
	return CaptureStep.IsValid();
}

void UAsyncFunctionResult::EndCaptureStep()
{
	check(IsInGameThread());
	CaptureStep.Reset();
}

TSharedRef<FJsonObject> UAsyncFunctionResult::GetValueJsonSchemaImpl() const
{
	using namespace UE::AsyncFunctionResult;
	FProperty* Property = GetClass()->FindPropertyByName(*ValuePropertyName);
	if (!Property)
	{
		return Private::MakeNullValueJsonSchema();
	}

	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	const FName FeatureName = IAsyncFunctionResultJsonConverter::GetModularFeatureName();
	if (ModularFeatures.IsModularFeatureAvailable(FeatureName))
	{
		return ModularFeatures.GetModularFeature<IAsyncFunctionResultJsonConverter>(FeatureName)
			.PropertyToJsonSchema(Property);
	}
	TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Property);
	check(Schema.IsValid());
	return Schema.ToSharedRef();
}

TSharedRef<FJsonObject> UAsyncFunctionResult::GetValueJsonSchema(TSubclassOf<UAsyncFunctionResult> Class)
{
	check(Class);
	const UAsyncFunctionResult* ClassDefaultObject = Cast<UAsyncFunctionResult>(Class->GetDefaultObject());
	check(ClassDefaultObject);
	return ClassDefaultObject->GetValueJsonSchemaImpl();
}

UClass* UAsyncFunctionResult::MatchesProperty(TNotNull<const FProperty*> Property)
{
	TObjectPtr<UClass> Class;
	if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
	{
		Class = ObjectProperty->PropertyClass;
		if (!Class->IsChildOf<UAsyncFunctionResult>())
		{
			Class = nullptr;
		}
	}
	return Class;
}
