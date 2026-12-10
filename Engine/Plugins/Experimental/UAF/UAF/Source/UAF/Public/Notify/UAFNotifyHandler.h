// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Variables/AnimNextSharedVariables.h"
#include "UAFNotifyHandler.generated.h"

#define UE_API UAF_API

class UUAFNotifyHandlerFactory;
class UAnimNotify;
class UAnimNotifyState;
struct FUAFNotifyPayload;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

// How the dispatcher resolves same-class notifies firing in one tick.
UENUM()
enum class EUAFNotifyFilterMode : uint8
{
	// Fire every notify, no grouping.
	FireAll,
	// Highest-weight source wins. The rest are dropped.
	HighestWeight,
	// Prefer the source blending IN. Tiebreak by weight.
	MostRecentlyActive,
	// HighestWeight plus a debounce window (see DebounceTime).
	DebounceHighestWeight,
	// MostRecentlyActive plus the same debounce window.
	DebounceMostRecentlyActive,
};

// On a notify state winning-instance switch, the lifecycle dispatched to the handler.
UENUM()
enum class EUAFNotifyStateSwitchBehavior : uint8
{
	// Treat as one continuous notify-state across the switch. Default.
	Continue,
	// Call End on the outgoing instance and Begin on the incoming one.
	EndThenBegin,
};

/** 
 * UAF Notify Handler asset. Hosts either RigVM events or virtual method overrides to execute when a notify is fired. 
 * UUAFAnimNotify[State] provides a `Handler` default field to automatically associate a payload with a handler.
 * Handlers can read / write to any shared variables in use. See FUAFRigVMComponent::FindCallTargets for more info on that.
 * 
 * It is not implemented yet, but the architecture supports multiple handlers on a single notify & handler unregistration.
 * Handlers can observe any notify, even existing ABP ones that do not derive from UAF Anim Notify.
 */
UCLASS(MinimalAPI, BlueprintType)
class UUAFNotifyHandler : public UUAFSharedVariables
{
	GENERATED_BODY()

public:
	UE_API UUAFNotifyHandler(const FObjectInitializer& ObjectInitializer);

	UE_API virtual void PostLoad() override;

	// Get the notify subclass this handler responds to.
	UE_API TSoftClassPtr<UObject> GetNotifyClass() const;

	// Sets the notify subclass this handler responds to.
	UE_API void SetNotifyClass(const TSoftClassPtr<UObject>& InNotifyClass);

	// Get how the dispatcher resolves same-class notifies in one tick.
	UE_API EUAFNotifyFilterMode GetFilterMode() const;

	// Sets how same-class notifies are resolved in one tick.
	UE_API void SetFilterMode(EUAFNotifyFilterMode InFilterMode);

	// Get debounce window in seconds for the Debounce filter modes.
	UE_API float GetDebounceTime() const;

	// Sets the debounce window in seconds for the Debounce filter modes.
	UE_API void SetDebounceTime(float InDebounceTime);

	// Get lifecycle dispatched on a mid-span winning-instance switch.
	UE_API EUAFNotifyStateSwitchBehavior GetStateSwitchBehavior() const;

	// Sets the lifecycle dispatched on a mid-span winner switch.
	UE_API void SetStateSwitchBehavior(EUAFNotifyStateSwitchBehavior InStateSwitchBehavior);

	// Get whether notifies are sampled one frame ahead. Always true for immediate handlers.
	UE_API bool GetShouldPredictNotify() const;

	// Sets whether this handler's notifies are speculatively sampled one frame ahead.
	UE_API void SetShouldPredictNotify(bool bInShouldPredictNotify);

	// Get whether this handler's notify states fire one frame early from the predicted look-ahead.
	UE_API bool GetIsImmediate() const;

	// Sets whether this handler's notify states fire one frame early from the look-ahead. Implies prediction.
	UE_API void SetIsImmediate(bool bInImmediateNotify);

	// Override true if this is native and should execute the C++ virtuals below (Not RigVM Scripts).
	virtual bool IsNativeNotifyHandler() const { return false; }

	// C++ notify handler API. Cast the provided notify to NotifyClass above to access your notify's payload
	virtual void HandleNotify(UAnimNotify* Notify, const FUAFNotifyPayload& Payload) {}
	virtual void HandleNotifyBegin(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) {}
	virtual void HandleNotifyTick(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) {}
	virtual void HandleNotifyEnd(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) {}

	// True copies payload and executes handler on module GT task queue, false runs on WT.
	virtual bool RunNativeHandlerOnGameThread() const { return true; }

#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:

	// The notify subclass this handler responds to. The class's UPROPERTYs become output pins on event nodes.
	UPROPERTY(EditAnywhere, Category="Notify", meta=(AllowedClasses="/Script/Engine.AnimNotify,/Script/Engine.AnimNotifyState", AllowPrivateAccess="true"))
	TSoftClassPtr<UObject> NotifyClass;

	// How the dispatcher resolves same-class notifies in one tick.
	UPROPERTY(EditAnywhere, Category="Notify Filtering", meta=(AllowPrivateAccess="true"))
	EUAFNotifyFilterMode FilterMode = EUAFNotifyFilterMode::HighestWeight;

	// Debounce window (seconds) for the Debounce filter modes.
	UPROPERTY(EditAnywhere, Category="Notify Filtering", meta=(ClampMin="0.0", EditCondition="FilterMode==EUAFNotifyFilterMode::DebounceHighestWeight || FilterMode==EUAFNotifyFilterMode::DebounceMostRecentlyActive", EditConditionHides, AllowPrivateAccess="true"))
	float DebounceTime = 1.0f / 30.0f;

	// On a mid-span winner switch, End the old plus Begin the new, or continue. Unused by FireAll (per-instance).
	UPROPERTY(EditAnywhere, Category="Notify Filtering", meta=(EditCondition="FilterMode != EUAFNotifyFilterMode::FireAll", EditConditionHides, AllowPrivateAccess="true"))
	EUAFNotifyStateSwitchBehavior StateSwitchBehavior = EUAFNotifyStateSwitchBehavior::EndThenBegin;

	// True to enable notify prediction: records an additional, speculative frame ahead sample to facilitate same-frame transitions.
	UPROPERTY(EditAnywhere, Category="Notify", meta=(AllowPrivateAccess="true"))
	bool bShouldPredictNotify = false;

	// True to fire this handler's notify states one frame early. Use QueueTaskNextBeginAnimTick to fire at next frame begin if needed.
	UPROPERTY(EditAnywhere, Category="Notify", meta=(AllowPrivateAccess="true"))
	bool bImmediateNotify = false;
	
	friend class UUAFNotifyHandlerFactory;
	friend struct UE::UAF::UncookedOnly::FUtils;
};

#undef UE_API
