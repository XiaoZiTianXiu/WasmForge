// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Module/ModuleEvents.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "StructUtils/InstancedStruct.h"

#include "UAFNotifyDispatcherComponent.generated.h"

struct FAnimNextTraitEvent;
struct FAnimNotifyEventReference;
struct FAnimNextGraphLODPose;
struct FUAFNotifyPayload;
struct FAnimNextModuleInstance;
class UAbstractSkeletonLabelBinding;
class UUAFNotifyHandler;

namespace UE::UAF
{
	struct FNotifyQueueDispatchEvent;
}

#define UE_API UAF_API

// Which stored notify-span set a query consults, in addition to the current frame's active spans.
// Note: Current can be populated from having a setup with multiple run anim nodes in the system.
UENUM()
enum class ENotifyQueryMode : uint8
{
	// Current frame's spans plus the one-frame-ahead predicted spans (speculative look-ahead).
	Predicted,
	// Current frame's spans plus last frame's spans.
	Previous,
};

// A modifier-node spawn requested by an immediate span. See UUAFSpawnModifierNotifyState.
//
// @TODO: We don't aim to solve the complications related to general purpose injection.
// If we later get that, we can update notify node spawning to use that as well.
USTRUCT()
struct FUAFNotifyModifierSpawnRequest
{
	GENERATED_BODY()

	// Tag of the injection site to spawn into. Required - there is no default placement.
	UPROPERTY()
	FGameplayTag SiteTag;

	// A FUAFNotifyInjectedModifierDesc that makes the modifier node to spawn.
	// Type-erased, because that type lives in a module that depends on this one.
	// The claiming site validates it before use.
	UPROPERTY()
	FInstancedStruct NodeDesc;

	// The producing span. Its NotifyInstanceID keys the spawned node's lifetime.
	UPROPERTY()
	FAnimNotifyEventReference SpanIdentity;

	// The only injection site that may claim this request, or null to let any site with the tag claim it.
	// The spawn handler sets it to the nearest site around the player with the request's tag.
	// See FUAFNotifyDispatchEntry::InjectionSite.
	const void* TargetInjectionSite = nullptr;

	// Set when the target site is destroyed before it claims this request. No site claims it then, and its span End cancels it.
	bool bTargetDestroyed = false;
};

struct FUAFNotifyEvaluationContext
{
	FAnimNextGraphLODPose* Pose = nullptr;
	const UAbstractSkeletonLabelBinding* LabelBinding = nullptr;
};

// Component used to store and dispatch notifies
USTRUCT()
struct FUAFNotifyDispatcherComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// FUAFModuleInstanceComponent interface
	virtual void OnTraitEvent(FAnimNextTraitEvent& Event) override;
	virtual void OnBeginExecution(float InDeltaTime) override;
	virtual void OnEndExecution(float InDeltaTime) override;

	// FUAFAssetInstanceComponent interface
	virtual void OnBindToInstance() override;

public:

	// Notify queue to dispatch
	UPROPERTY()
	FAnimNotifyQueue NotifyQueue;

	// Active notify spans this frame. Diffed against Previous at end of frame for End Notify Dispatches.
	UPROPERTY()
	TArray<FUAFNotifyDispatchEntry> CurrentAnimNotifySpans;

	// Last frame's active spans - the baseline for End detection.
	UPROPERTY()
	TArray<FUAFNotifyDispatchEntry> PreviousAnimNotifySpans;

	// Last frame's predicted spans for this frame. Not dispatched, used to facilitate same frame transitions.
	UPROPERTY()
	TArray<FUAFNotifyDispatchEntry> PredictedAnimNotifySpans;

	// Last frame's predicted points for this frame. Not dispatched, used to facilitate same frame transitions.
	UPROPERTY()
	TArray<FUAFNotifyDispatchEntry> PredictedAnimNotifyPoints;

	// Skeletal mesh component to 'fake' dispatch from if any. For legacy ABP Notify support.
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> SkeletalMeshComponent;

public:

	// Per anim node update, process notify points / spans
	UAF_API void HandleNotifies(float InDeltaTime);

	// API to query notify spans active of a given type.
	UAF_API void GetActiveNotifySpans(const UClass* InNotifyStateClass, ENotifyQueryMode InMode, TArray<const FUAFNotifyDispatchEntry*>& OutSpans) const;

	// Queue a modifier node spawn request.
	UAF_API void RequestSpawnModifierNode(FUAFNotifyModifierSpawnRequest&& InRequest);

	// Signal the span's modifier node to be pruned. 
	UAF_API void RequestDespawnModifierNode(const FAnimNotifyEventReference& InSpanIdentity);

	// Gets access to pending modifier spawns. Processing can't be done directly here due to need for update environment.
	UAF_API TArray<FUAFNotifyModifierSpawnRequest>& GetPendingModifierSpawns();

	// Gets access to pending modifier despawns. Processing can't be done directly here due to need for update environment.
	UAF_API TArray<int32>& GetPendingModifierDespawns();

public:

	// Live pose from the current anim node update pass with the label binding it was evaluated with.
	FUAFNotifyEvaluationContext CurrentEvaluationContext;

	// Transient payload per event fire. Exists on component for easy access.
	const FUAFNotifyPayload* CurrentPayload = nullptr;

private:

	// Triggers a single anim notify point in the dispatcher
	void HandleNotifyPoint(float InDeltaTime, UE::UAF::FNotifyQueueDispatchEvent* InDispatcher, const FAnimNotifyEventReference& EventReference);

	// Invoke a handler's event (native or RigVM). Sets CurrentPayload for the handler RigUnit to read back.
	bool DispatchHandler(FAnimNextModuleInstance& InModuleInstance, UUAFNotifyHandler* InHandlerAsset, FName InEventName, FUAFNotifyPayload& InPayload);

	// HandleNotifies passes: dispatch points / span begins / span ticks
	void HandlePoints(FAnimNextModuleInstance& InModuleInstance, float InDeltaTime);
	void HandleSpans(FAnimNextModuleInstance& InModuleInstance, float InDeltaTime);

	// OnEndExecution passes: route this frame's legacy engine notify queue, then dispatch per-frame span Ends.
	void RouteLegacyNotifies(FAnimNextModuleInstance& InModuleInstance, UE::UAF::FNotifyQueueDispatchEvent* InQueueEvent, float InDeltaTime);
	void HandleSpanEnds(FAnimNextModuleInstance& InModuleInstance, UE::UAF::FNotifyQueueDispatchEvent* InQueueEvent, float InDeltaTime);

private:

	// Modifiers spawn requests that have yet to be processed.
	UPROPERTY()
	TArray<FUAFNotifyModifierSpawnRequest> PendingModifierSpawns;

private:

	// Helper struct to manage debouncing
	struct FDebounceState
	{
		// True once this notify class has fired at least once. The first fire is never debounced.
		bool bHasFired = false;

		// Last time this notify class fired
		double LastFireTime = 0.0;

		// Last anim fired. Owns this debounce window, so we do not debounce if the source is the same.
		TWeakObjectPtr<const UAnimSequenceBase> LastFiredAnim;
	};

	// Debounce state per class.
	TMap<TObjectPtr<const UClass>, FDebounceState> DebounceStateByClass;

	// Time accumated during begin execution. Used to identify when debounce windows pass.
	double AccumulatedTime = 0.0;

	// UAF notify points collected this anim node update pass.
	TArray<FUAFNotifyDispatchEntry> PendingPointEntries;

	// UAF notify spans collected this anim node update pass.
	TArray<FUAFNotifyDispatchEntry> PendingSpanEntries;

	// UAF Notify points predicted for some future DT. Currently unused, but would make sense to expose later.
	TArray<FUAFNotifyDispatchEntry> PendingPredictedPointEntries;

	// UAF Notify spans predicted for some future DT.
	TArray<FUAFNotifyDispatchEntry> PendingPredictedSpanEntries;

	// NotifyInstanceIDs of spawned modifiers whose span has ended
	TArray<int32> PendingModifierDespawns;

	// Span classes this frame. Used to determine Begin / End Notify firing. Not reflected due to class rooting.
	TSet<const UClass*> CurrentNotifySpanClasses;

	// Span classes last frame. Used to determine Begin / End Notify firing. Not reflected due to class rooting.
	TSet<const UClass*> PreviousNotifySpanClasses;

	// Module-local source of NotifyInstanceIDs.
	int32 NextNotifyInstanceId = 0;
};

namespace UE::UAF
{
	// Event that dispatches to the module
	struct FNotifyDispatchEvent : public FAnimNextTraitEvent
	{
		DECLARE_ANIM_TRAIT_EVENT(FNotifyDispatchEvent, FAnimNextTraitEvent)

		// Each notify carries weight/blending-out/source-anim metadata.
		TArray<FUAFNotifyDispatchEntry> Notifies;

		// Speculative predicted notifies using some prediction mechanism (Ex: double DT).
		TArray<FUAFNotifyDispatchEntry> PredictedNotifies;
	};

	// Event that dispatches from the module to gameplay
	struct FNotifyQueueDispatchEvent : public FAnimNextModule_ActionEvent
	{
		DECLARE_ANIM_TRAIT_EVENT(FNotifyQueueDispatchEvent, FAnimNextModule_ActionEvent)

		// FAnimNextModule_ActionEvent interface
		virtual bool IsThreadSafe() const override { return bIsThreadSafe; }
		virtual void Execute() const override;

		// The various events to dispatch
		TArray<FAnimNotifyEventReference> EventsToNotify;
		TArray<FAnimNotifyEventReference> EventsToEnd;
		TArray<FAnimNotifyEventReference> EventsToBegin;
		TArray<FAnimNotifyEventReference> EventsToTick;

		// Skeletal mesh component to dispatch as
		TWeakObjectPtr<USkeletalMeshComponent> WeakSkeletalMeshComponent;

		// Delta time to apply to notifies
		float DeltaSeconds = 0.0f;

		// Whether this queue thread safe to dispatch
		bool bIsThreadSafe = false;
	};
}

#undef UE_API