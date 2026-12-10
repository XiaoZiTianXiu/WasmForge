// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SubsonicEventCollection.h"
#include "SubsonicExecutor.h"
#include "SubsonicHandles.h"
#include "UObject/Object.h"

#include "SubsonicEventCollectionObjects.generated.h"

#define UE_API SUBSONICENGINE_API

namespace UE::Subsonic
{
	UCLASS(MinimalAPI, BlueprintType)
	class USubsonicEventCollection final : public UObject, public Core::ISubsonicEventCollectionCore
	{
		GENERATED_BODY()

	public:
		UE_API virtual const Core::FSubsonicEventCollectionDefinition& GetDefinition() const override;

#if WITH_EDITOR
		UE_API static FName GetDefinitionPropertyName();
#endif // WITH_EDITOR

		UE_API Core::FCollectionHandle GetHandle() const;

#if WITH_EDITOR
		UE_INTERNAL UE_API Core::FSubsonicEventCollectionDefinition& GetMutableDefinition();
#endif // WITH_EDITOR

		UE_API void SetDefinition(Core::FSubsonicEventCollectionDefinition&& Definition);

	private:
		UPROPERTY(EditAnywhere, Category = "Subsonic", meta = (ShowOnlyInnerProperties))
		Core::FSubsonicEventCollectionDefinition CollectionDefinition;

		virtual void PostInitProperties() override;
		virtual void PostLoad() override;
		virtual void BeginDestroy() override;

#if WITH_EDITOR
		virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
		virtual void PostEditUndo() override;
#endif // WITH_EDITOR
	};

	// Executor handle for a Subsonic Event Collection.
	UCLASS(MinimalAPI, BlueprintType)
	class USubsonicEventCollectionExecutor final : public UObject
	{
		GENERATED_BODY()

	public:
		virtual void BeginDestroy() override;

		// Creates a transient executor that is bound to the given collection.
		UE_API static USubsonicEventCollectionExecutor* Create(UObject& Parent, FName Name, const USubsonicEventCollection& InCollection, Audio::FDeviceId DeviceId);

		// Executes an event with the given gameplay tag if it exists.
		// Returns true if event was found and executed, false otherwise.
		//
		// BlueprintInternalUseOnly: callers in Blueprint graphs should use the
		// Execute Subsonic Event K2Node (UK2Node_ExecuteSubsonicEvent), which
		// surfaces a dropdown of the bound Collection's public events and
		// strongly-typed per-parameter pins, then expands into ExecuteEventBP.
		UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, Category = "Subsonic|Internal", meta = (AutoCreateRefTerm = "Parameters"))
		UE_API bool ExecuteEvent(FGameplayTag EventTag, const FSubsonicParameterStore& Parameters);

		struct FPinValueRef
		{
			FName Name;
			const FProperty* Property = nullptr;
			const void* Address = nullptr;
		};

		// Inflates Store from a flat array of pin-value triplets. Each non-empty
		// triplet is forwarded to FSubsonicParameterStore::SetValue (which lazily
		// grows the bag schema and copies the value via FInstancedPropertyBag).
		// Triplets with NAME_None, null Property, or null Address are skipped.
		UE_API static void InflateStoreFromPinValues(FSubsonicParameterStore& OutStore, TConstArrayView<FPinValueRef> PinValues);

		// Native worker invoked by execExecuteEventBP. Builds a fresh parameter
		// store from PinValues, overlays Override on top, and forwards to the
		// existing FSubsonicExecutor::ExecuteEvent path. Exposed so unit tests
		// can drive the runtime path without a script-stack mock.
		UE_API bool ExecuteWithPinValues(FGameplayTag EventTag, TConstArrayView<FPinValueRef> PinValues, const FSubsonicParameterStore& Override);

		// CustomThunk-driven Blueprint entry point spawned by UK2Node_ExecuteSubsonicEvent.
		// Reads (FName, wildcard) pairs off the BP script stack until the variadic
		// terminator and forwards them to ExecuteWithPinValues. Not callable from
		// native code directly -- use ExecuteWithPinValues for that.
		UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, CustomThunk,
			Category = "Subsonic|Internal",
			meta = (Variadic, AutoCreateRefTerm = "Override"))
		UE_API bool ExecuteEventBP(FGameplayTag EventTag, UPARAM(Ref) const FSubsonicParameterStore& Override);

		DECLARE_FUNCTION(execExecuteEventBP);

		// Returns collection executor is bound to.
		UE_API const USubsonicEventCollection* GetCollection() const;

		// Returns collection executor is bound to and asserts if no collection is set.
		UE_API const USubsonicEventCollection& GetCollectionChecked() const;

		// Returns underlying executor UObject wraps.
		UE_API const Core::FSubsonicExecutor& GetExecutor() const;

		// Returns whether this executor is valid (has a valid ID and is bound to an event collection)
		UE_API bool IsValid() const;

		// Unregisters the underlying executor implementation, clearing
		// any state pertaining to the given executor managed by subscribers
		// and releasing association with the provided collection when created.
		UE_API void Unregister();

	private:
		UPROPERTY(Transient, BlueprintReadOnly, Category = "Subsonic", meta = (AllowPrivateAccess))
		TObjectPtr<const USubsonicEventCollection> Collection;

		TSharedPtr<Core::FSubsonicExecutor> Executor;
	};
} // namespace UE::Subsonic

#undef UE_API // SUBSONICENGINE_API
