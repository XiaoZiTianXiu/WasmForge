// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

#include "Containers/UnrealString.h"
#include "Delegates/DelegateCombinations.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/NotNull.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultCaptureStep.h"

#include "AsyncFunctionResult.generated.h"

class FProperty;

#define UE_API ASYNCFUNCTIONRESULT_API

/// Notified when an async UFUNCTION result completes successfully or with an error.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAsyncFunctionResultCompleted,
	UAsyncFunctionResult*, Result);

/// Base class for a UFUNCTION's asynchronous return value, analogous to a promise.
///
/// Asynchronous UFUNCTIONs should *not* use this base class directly, instead they should define
/// or use an existing derivative of this class that adds a typed value property (see e.g.
/// ToolsetRegistry's UToolCallAsyncResultString for an example built on this base).
///
/// A UFUNCTION returns a derivative of this class to indicate a pending result instead of
/// blocking. When the asynchronous operation completes it should perform one of the following:
/// * If successful, use MaybeBroadcastSuccessfulCompletion() from the derived class - ideally
///   implemented in a method called `SetValue` - to notify listeners of the `OnCompleted`
///   delegate, set bIsComplete to true and set the result's value.
/// * If an error occurs, use SetError() to set the `Error` property, set bIsComplete to true and
///   notify listeners of the `OnCompleted` delegate.
UCLASS(BlueprintType, Blueprintable, MinimalAPI)
class UAsyncFunctionResult : public UObject
{
	GENERATED_BODY()

public:
	/// Whether the associated call is complete and the result via Value (if the subclass adds
	/// one) or Error is available to read.
	///
	/// @warning Do *not* set this from C++, instead use SetError() or SetValue() if implemented
	/// by the subclass.
	UPROPERTY(BlueprintReadOnly, Category = "AsyncFunctionResult")
	bool bIsComplete = false;

	/// Notified when the call completes successfully or with an error.
	UPROPERTY(BlueprintAssignable, Category = "AsyncFunctionResult")
	FAsyncFunctionResultCompleted OnCompleted;

	/// If this is a non-empty string, an error occurred while executing the call that returned
	/// this instance. An empty string indicates either no error occurred or the call is not
	/// complete.
	///
	/// @warning Do *not* set this from C++, instead use SetError() or SetValue() if implemented
	/// by the subclass.
	UPROPERTY(BlueprintReadOnly, Category = "AsyncFunctionResult")
	FString Error;

	/// Complete this result with an error and notify listeners of OnCompleted.
	///
	/// @returns true if the result was completed with the error, false otherwise.
	///
	/// @note This is thread safe, the Error property will always be updated and OnCompleted
	/// will be signaled on the main thread.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API bool SetError(const FString& InError);

	/// Broadcast to subscribers of the OnCompleted delegate if the result is already complete.
	///
	/// This *must* be called after subscribing to OnCompleted to ensure a listener receives a
	/// notification when the result is already complete.
	///
	/// @returns true if the result was complete, false otherwise.
	///
	/// @note This is thread safe, OnCompleted will always be signaled on the main thread.
	///
	/// @remark Ideally we would override subscription methods for the OnCompleted delegate and
	/// notify subscribers there, but unfortunately that isn't possible.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API bool BroadcastOnCompletedIfComplete();

	/// Get the JSON representation of the Value. If the associated call is not complete or an
	/// error occurred, this returns an empty string.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API FString GetValueAsJsonString() const;

	/// Get the JSON representation of the Value. If the associated call is not complete or an
	/// error occurred, this returns an empty (null) shared pointer.
	///
	/// The default implementation looks for a property named `Value` on this class and converts
	/// it via the registered IAsyncFunctionResultJsonConverter modular feature, falling back to
	/// plain JsonUtilities conversion when none is registered. When there is no `Value` property,
	/// this returns a JSON null once complete.
	UE_API virtual TSharedPtr<FJsonValue> GetValueAsJson() const;

	/// Install the dispatching context for the call that produced this result.
	///
	/// @param InContext The call's context, or unset when the dispatcher has none to give.
	///
	/// @note Game thread only, may only be called at most once per result.
	UE_API void SetToolCallContext(TOptional<UE::AsyncFunctionResult::FAsyncFunctionResultContext> InContext);

	/// Identity of the call that produced this result.
	///
	/// @returns The installed id, or an empty string when no context has been installed.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API FString GetToolCallId() const;

	/// The context installed on this result.
	///
	/// @returns The installed context, or null when no dispatch installed one. Valid for this
	///   result's lifetime and never mutated after installation, so it is safe to read from any
	///   thread.
	UE_API const UE::AsyncFunctionResult::FAsyncFunctionResultContext* GetToolCallContext() const;

	/// The token installed on this result.
	///
	/// @returns The installed token, or a null token when none has been installed. Handing it out
	///   grants no new authority: the token is const, so a holder can only poll it.
	UE_API UE::AsyncFunctionResult::FCancellationToken GetCancellationToken() const;

	/// Whether cancellation has been requested for the call that produced this result.
	///
	/// @returns true once an installed token's source has been canceled; false when no token is
	///   installed or no cancellation has been requested.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API bool IsCanceled() const;

	/// Install this call's capture buffer for one step of the tool's work.
	///
	/// @returns true if this call opened a step and must close it with EndCaptureStep; false if
	///   there was nothing to open: the call has no buffer to capture into, a step is already
	///   open, or the editor refused the step because another capture or an editor transaction
	///   is open.
	///
	/// @note Game thread only. Asserts in Debug and Development builds when the
	///   AsyncFunctionResultEditor module cannot be loaded.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API bool BeginCaptureStep();

	/// Take this call's capture buffer back out, ending the step BeginCaptureStep opened.
	///
	/// Only end a step that BeginCaptureStep opened for you: a false return can mean an
	/// outer caller's step is already open, and ending that one leaves its remaining work
	/// uncaptured. Ending with no step open does nothing.
	///
	/// @note Game thread only.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API void EndCaptureStep();

public:
	// Get the JSON schema for an async result class' value.
	static UE_API TSharedRef<FJsonObject> GetValueJsonSchema(TSubclassOf<UAsyncFunctionResult> Class);

	// Check whether a property references an async result class.
	// Returns the async result UClass if the property is an FObjectProperty whose class
	// derives from UAsyncFunctionResult, nullptr otherwise.
	static UE_API UClass* MatchesProperty(TNotNull<const FProperty*> Property);

protected:
	UE_API virtual TSharedRef<FJsonObject> GetValueJsonSchemaImpl() const;

protected:
	/// Broadcast that the result is complete if it hasn't already been completed.
	///
	/// @returns true if the broadcast was executed or scheduled, false otherwise.
	///
	/// @note To make this thread safe, if this isn't called on the main thread, SetFinalState
	/// will not be called until the next main thread update so be careful that SetFinalState does
	/// not reference any data on the stack.
	UE_API bool MaybeBroadcastCompletion(TFunction<void()>&& SetFinalState);

	/// Broadcast a successful completion with a value.
	///
	/// @returns true if the broadcast was executed or scheduled, false otherwise.
	///
	/// @note InValue must be movable, as ValueToSet must be set on the main thread.
	template<typename ValueT>
	bool MaybeBroadcastSuccessfulCompletion(ValueT&& InValue, ValueT& ValueToSet)
	{
		return MaybeBroadcastCompletion(
			[InValue = MoveTemp(InValue), &ValueToSet]() mutable -> void
			{
				ValueToSet = MoveTemp(InValue);
			});
	}

	/// Broadcast a successful completion while setting no value.
	///
	/// Do *not* use this from C++, use MaybeBroadcastCompletion() or
	/// MaybeBroadcastSuccessfulCompletion() instead to ensure a value is always set on successful
	/// completion.
	///
	/// This *should only* be used by Blueprints or scripting subclasses to complete a result
	/// after setting the object's Value property.
	///
	/// @returns true if the broadcast was executed or scheduled, false otherwise.
	UFUNCTION(BlueprintCallable, Category = "AsyncFunctionResult")
	UE_API bool MaybeBroadcastCompletionWithNoValue();

private:

	// Broadcast OnCompleted and clear all listeners from the delegate.
	void BroadcastOnCompleted();

private:
	// Lifecycle of this result's one completion. Claimed by the first completer from any thread;
	// promoted to Published by the game thread once the final state has been written. The two
	// states are distinct because a claimed result has neither Error nor Value set yet, so
	// treating it as complete resolves subscribers with an empty success.
	enum class ECompletionState : uint8
	{
		Unclaimed,
		Claimed,
		Published,
	};
	std::atomic<ECompletionState> CompletionState{ECompletionState::Unclaimed};

	// The dispatching call's context. Written once on the game thread, then immutable.
	UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;

	// Publishes Context. Stored with release after its fields are written and loaded with
	// acquire, so a worker polling IsCanceled() either sees no context or sees one that is
	// finished being written - no lock, and nothing to allocate.
	std::atomic<bool> bContextInstalled{false};

	// The open step for one of the tool's steps, set between BeginCaptureStep and
	// EndCaptureStep; null when no step is open. At most one: a step is a span of game-thread
	// time, and the tool cannot be in two of them at once.
	//
	// Per result rather than per registry, so overlapping calls each capture into their own
	// buffer. A step left open by a driver that never resumed is released with this result.
	TUniquePtr<UE::AsyncFunctionResult::ICaptureStep> CaptureStep;

	static FString ValuePropertyName;
};

#undef UE_API
