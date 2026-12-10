// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/UAFNotifyDispatcherComponent.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNextExecuteContext.h"
#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "Component/AnimNextComponent.h"
#include "AnimNextRigVMFunctionData.h"
#include "Module/AnimNextModuleContextData.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Notify/UAFNotifyPayload.h"
#include "Notify/RigUnit_HandleNotifyEvents.h"
#include "Notify/UAFAnimNotify.h"
#include "Notify/UAFNotifyHandler.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "Script/UAFRigVMComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyDispatcherComponent)

namespace UE::UAF::Notify
{
	// FireAll -> every group index; any filtered mode -> the single winning index (empty if the group is empty).
	static TArray<int32, TInlineAllocator<4>> FilterNotifies(const TArray<FUAFNotifyDispatchEntry>& InEntries, TConstArrayView<int32> InGroup, EUAFNotifyFilterMode InMode)
	{
		TArray<int32, TInlineAllocator<4>> Winners;
		if (InMode == EUAFNotifyFilterMode::FireAll)
		{
			Winners.Append(InGroup.GetData(), InGroup.Num());
			return Winners;
		}

		// Check for most recently active. No need to check for highest weight as that is the default / fallback behavior.
		const bool bMostRecentlyActive = InMode == EUAFNotifyFilterMode::MostRecentlyActive || InMode == EUAFNotifyFilterMode::DebounceMostRecentlyActive;

		// Winner in a same-class group. Highest weight, or blending-in for MRA.
		auto SelectBest = [&InEntries, bMostRecentlyActive](TConstArrayView<int32> InCandidates) -> int32
		{
			int32 BestNotifyIndex = INDEX_NONE;
			for (int32 CanidateNotifyIndex : InCandidates)
			{
				if (BestNotifyIndex == INDEX_NONE)
				{
					BestNotifyIndex = CanidateNotifyIndex;
					continue;
				}

				const FUAFNotifyDispatchEntry& CandidateNotify = InEntries[CanidateNotifyIndex];
				const FUAFNotifyDispatchEntry& BestNotify = InEntries[BestNotifyIndex];

				bool bCandidateWins = false;
				if (bMostRecentlyActive && BestNotify.bIsBlendingOut != CandidateNotify.bIsBlendingOut)
				{
					// Blend out state mismatch and most recent active filtering, always prefer
					bCandidateWins = !CandidateNotify.bIsBlendingOut;
				}
				else
				{
					// When blend out state is the same or not MostRecentlyActive filtering, always fall back to weight
					bCandidateWins = CandidateNotify.Weight > BestNotify.Weight;
				}

				if (bCandidateWins)
				{
					BestNotifyIndex = CanidateNotifyIndex;
				}
			}
			return BestNotifyIndex;
		};

		const int32 WinnerIndex = SelectBest(InGroup);
		if (WinnerIndex != INDEX_NONE)
		{
			Winners.Add(WinnerIndex);
		}
		return Winners;
	}

	// Build notify agnostic payload for handlers to use
	static FUAFNotifyPayload BuildPayload(const FAnimNotifyEvent& InEvent, const FUAFNotifyDispatchEntry& InEntry,
		UObject* InNotifyInstance, float InDuration, float InDeltaTime, const FUAFNotifyEvaluationContext& InEvaluationContext)
	{
		ensureMsgf(InEntry.Ref.GetNotifyInstanceID() != INDEX_NONE, TEXT("Notify dispatched without an instance id."));

		FUAFNotifyPayload Payload;
		Payload.SetNotifyStartTime(InEvent.GetTime());
		Payload.SetNotifyTotalDuration(InDuration);
		Payload.SetNotifyActiveTime(FMath::Max(0.0f, InEntry.Ref.GetCurrentAnimationTime() - InEvent.GetTime()));
		Payload.SetCurrentWeight(InEntry.Weight);
		Payload.SetIsBlendingOut(InEntry.bIsBlendingOut);
		Payload.SetInjectionSite(InEntry.InjectionSite);
		Payload.SetDeltaTime(InDeltaTime);
		Payload.SetAnimation(Cast<UAnimSequenceBase>(InNotifyInstance->GetOuter()));
		Payload.SetNotifyInstance(InNotifyInstance);
		Payload.SetEventReference(InEntry.Ref);
		Payload.SetEvaluatedPose(InEvaluationContext.Pose);
		Payload.SetLabelBinding(InEvaluationContext.LabelBinding);
		return Payload;
	}

	// Below-threshold notifies are filtered out (engine parity). Default gate 0.
	static bool MeetsTriggerWeight(const FUAFNotifyDispatchEntry& InEntry)
	{
		const FAnimNotifyEvent* Event = InEntry.Ref.GetNotify();
		return Event != nullptr && InEntry.Weight >= Event->TriggerWeightThreshold;
	}

	static void InvokeNativeHandler(UUAFNotifyHandler* InHandler, FName InEventName, const FUAFNotifyPayload& InPayload)
	{
		UObject* Instance = InPayload.GetNotifyInstance();
		if (InEventName == FRigUnit_HandleNotify::EventName)
		{
			InHandler->HandleNotify(Cast<UAnimNotify>(Instance), InPayload);
		}
		else if (InEventName == FRigUnit_HandleNotifyBegin::EventName)
		{
			InHandler->HandleNotifyBegin(Cast<UAnimNotifyState>(Instance), InPayload);
		}
		else if (InEventName == FRigUnit_HandleNotifyTick::EventName)
		{
			InHandler->HandleNotifyTick(Cast<UAnimNotifyState>(Instance), InPayload);
		}
		else if (InEventName == FRigUnit_HandleNotifyEnd::EventName)
		{
			InHandler->HandleNotifyEnd(Cast<UAnimNotifyState>(Instance), InPayload);
		}
	}

	// Finds the span with the same engine notify event in a prior dispatched set, or null.
	static const FUAFNotifyDispatchEntry* FindSpan(const TArray<FUAFNotifyDispatchEntry>& InSpans, const FAnimNotifyEvent& InEvent)
	{
		return InSpans.FindByPredicate([&InEvent](const FUAFNotifyDispatchEntry& InEntry)
		{
			const FAnimNotifyEvent* Other = InEntry.Ref.GetNotify();
			return Other != nullptr && InEvent == *Other;
		});
	}

}

void FUAFNotifyDispatcherComponent::OnBindToInstance()
{
	// Default to the current host's skeletal mesh component, if any
	FAnimNextModuleInstance& ModuleInstance = GetModuleInstance();
	const FUAFSystemOutputComponent& ComponentReference = ModuleInstance.GetOrAddComponent<FUAFSystemOutputComponent>();
	SkeletalMeshComponent = ComponentReference.GetSkeletalMeshComponent();
	NotifyQueue.PredictedLODLevel = SkeletalMeshComponent ? SkeletalMeshComponent->GetPredictedLODLevel() : 0;
}

void FUAFNotifyDispatcherComponent::OnBeginExecution(float InDeltaTime)
{
	// Advance the debounce clock once per module tick here to avoid accumulating per RunAnimNode in graph
	AccumulatedTime += InDeltaTime;
}
 
bool FUAFNotifyDispatcherComponent::DispatchHandler(FAnimNextModuleInstance& InModuleInstance, UUAFNotifyHandler* InHandlerAsset,
	FName InEventName, FUAFNotifyPayload& InPayload)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Notify;

	if (InHandlerAsset == nullptr)
	{
		return false;
	}

	InPayload.SetHostComponent(Cast<UUAFComponent>(InModuleInstance.GetObject()));
	InPayload.SetVariablesOwner(GetAssetInstancePtr());

	if (InHandlerAsset->IsNativeNotifyHandler())
	{
		if (InHandlerAsset->RunNativeHandlerOnGameThread())
		{
			// GT-only. Capture payload by value so it stays reachable until the task runs.
			UUAFNotifyHandler* Handler = InHandlerAsset;
			const FName Event = InEventName;
			FUAFNotifyPayload PayloadCopy = InPayload;

			FAnimNextModuleInstance::RunTaskOnGameThread(
				[Handler, Event, PayloadCopy]()
				{
					InvokeNativeHandler(Handler, Event, PayloadCopy);
				});
		}
		else
		{
			InvokeNativeHandler(InHandlerAsset, InEventName, InPayload);
		}

		return true;
	}

	// Cheap pre-check. Skip if the VM does not declare this event.
	const URigVM* VM = InHandlerAsset->GetRigVM();
	if (VM == nullptr || !VM->ContainsEntry(InEventName))
	{
		return false;
	}

	FUAFRigVMComponent& ScriptComponent = InModuleInstance.GetOrAddComponent<FUAFRigVMComponent>();

	// Temp store payload on notify dispatcher compoment just for the run of this event.
	TGuardValue<const FUAFNotifyPayload*> PayloadGuard(CurrentPayload, &InPayload);
	const float HostDeltaTime = ScriptComponent.GetExtendedExecuteContext().GetPublicDataSafe<FAnimNextExecuteContext>().GetDeltaTime<float>();
	FAnimNextModuleContextData ContextData(InModuleInstance, InEventName, HostDeltaTime);
	ContextData.SetOwnerAsset(InHandlerAsset);

	ScriptComponent.CallEventByName(ContextData);
	return true;
}

void FUAFNotifyDispatcherComponent::OnTraitEvent(FAnimNextTraitEvent& Event)
{
	if (UE::UAF::FNotifyDispatchEvent* NotifyDispatchEvent = Event.AsType<UE::UAF::FNotifyDispatchEvent>())
	{
		auto FilterNotifiesByType = [](TArray<FUAFNotifyDispatchEntry>& SourceNotifies,
			TArray<FUAFNotifyDispatchEntry>& PointNotifies, 
			TArray<FUAFNotifyDispatchEntry>& SpanNotifies, 
			TArray<FAnimNotifyEventReference>& LegacyNotifies)
		{
			for (const FUAFNotifyDispatchEntry& Entry : SourceNotifies)
			{
				const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
				const UUAFAnimNotify* UAFNotify = nullptr;
				const UUAFAnimNotifyState* UAFNotifyState = nullptr;

				if (NotifyEvent)
				{
					if (NotifyEvent->Notify)
					{
						UAFNotify = Cast<UUAFAnimNotify>(NotifyEvent->Notify);
					}
					else if (NotifyEvent->NotifyStateClass)
					{
						UAFNotifyState = Cast<UUAFAnimNotifyState>(NotifyEvent->NotifyStateClass);
					}
				}
			
				if (UAFNotify && UAFNotify->Handler)
				{
					PointNotifies.Add(Entry);
				}
				else if (UAFNotifyState && UAFNotifyState->Handler)
				{
					SpanNotifies.Add(Entry);
				}
				else if (!UAFNotify && !UAFNotifyState)
				{
					LegacyNotifies.Add(Entry.Ref);
				}
			}
		};

		// UAF-handler notifies go to Pending buffers. The rest go to NotifyQueue.
		TArray<FAnimNotifyEventReference> LegacyNotifyRefs;
		TArray<FAnimNotifyEventReference> Unused_PredictedLegacyNotifyRefs;

		FilterNotifiesByType(NotifyDispatchEvent->Notifies, PendingPointEntries, PendingSpanEntries, LegacyNotifyRefs);
		FilterNotifiesByType(NotifyDispatchEvent->PredictedNotifies, PendingPredictedPointEntries, PendingPredictedSpanEntries, Unused_PredictedLegacyNotifyRefs);

		if (LegacyNotifyRefs.Num() > 0)
		{
			NotifyQueue.AddAnimNotifies(LegacyNotifyRefs, 1.0f);
		}

		NotifyDispatchEvent->MarkConsumed();
	}
}

void FUAFNotifyDispatcherComponent::HandleNotifies(float InDeltaTime)
{
	// Nothing to handle. Span End is resolved later in OnEndExecution.
	if (PendingPointEntries.IsEmpty() && PendingSpanEntries.IsEmpty())
	{
		return;
	}

	FAnimNextModuleInstance& ModuleInstance = GetModuleInstance();
	HandlePoints(ModuleInstance, InDeltaTime);
	HandleSpans(ModuleInstance, InDeltaTime);

	PendingPointEntries.Reset();
	PendingSpanEntries.Reset();
}

void FUAFNotifyDispatcherComponent::GetActiveNotifySpans(const UClass* InNotifyStateClass, ENotifyQueryMode InMode, TArray<const FUAFNotifyDispatchEntry*>& OutSpans) const
{
	auto AppendMatching = [InNotifyStateClass, &OutSpans](const TArray<FUAFNotifyDispatchEntry>& InSpans)
	{
		for (const FUAFNotifyDispatchEntry& Entry : InSpans)
		{
			const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
			if (!NotifyEvent || !NotifyEvent->NotifyStateClass)
			{
				continue;
			}

			// If they pass in nullptr, give all spans
			if (!InNotifyStateClass || NotifyEvent->NotifyStateClass->IsA(InNotifyStateClass))
			{
				OutSpans.Add(&Entry);
			}
		}
	};

	AppendMatching(CurrentAnimNotifySpans);
	AppendMatching(InMode == ENotifyQueryMode::Predicted ? PredictedAnimNotifySpans : PreviousAnimNotifySpans);
}

void FUAFNotifyDispatcherComponent::RequestSpawnModifierNode(FUAFNotifyModifierSpawnRequest&& InRequest)
{
	PendingModifierSpawns.Add(MoveTemp(InRequest));
}

void FUAFNotifyDispatcherComponent::RequestDespawnModifierNode(const FAnimNotifyEventReference& InSpanIdentity)
{
	// Spawn handlers are immediate, so their span references always carry a stamped id.
	const int32 NotifyInstanceId = InSpanIdentity.GetNotifyInstanceID();
	if (NotifyInstanceId == INDEX_NONE)
	{
		return;
	}

	// If the spawn is still pending, no node was created - cancel it outright, 
	const int32 NumCancelled = PendingModifierSpawns.RemoveAll([NotifyInstanceId](const FUAFNotifyModifierSpawnRequest& Request)
	{
		return Request.SpanIdentity.GetNotifyInstanceID() == NotifyInstanceId;
	});

	// No pending request cancelled, add onto queue for removal next update when the appropriate update context exists.
	if (NumCancelled == 0)
	{
		PendingModifierDespawns.AddUnique(NotifyInstanceId);
	}
}

TArray<FUAFNotifyModifierSpawnRequest>& FUAFNotifyDispatcherComponent::GetPendingModifierSpawns()
{
	return PendingModifierSpawns;
}

TArray<int32>& FUAFNotifyDispatcherComponent::GetPendingModifierDespawns()
{
	return PendingModifierDespawns;
}

void FUAFNotifyDispatcherComponent::HandlePoints(FAnimNextModuleInstance& InModuleInstance, float InDeltaTime)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Notify;

	// Group point notifies by class. Below-threshold entries are dropped.
	TMap<const UClass*, TArray<int32, TInlineAllocator<4>>, TInlineSetAllocator<4>> NotifiesByClass;
	for (int32 Index = 0; Index < PendingPointEntries.Num(); ++Index)
	{
		const FUAFNotifyDispatchEntry& Entry = PendingPointEntries[Index];
		const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
		const UUAFAnimNotify* UAFNotify = NotifyEvent ? Cast<UUAFAnimNotify>(NotifyEvent->Notify.Get()) : nullptr;

		if (UAFNotify && UAFNotify->Handler && MeetsTriggerWeight(Entry))
		{
			NotifiesByClass.FindOrAdd(UAFNotify->GetClass()).Add(Index);
		}
	}

	for (const TPair<const UClass*, TArray<int32, TInlineAllocator<4>>>& Notifies : NotifiesByClass)
	{
		const UClass* NotifyClass = Notifies.Key;
		const TArray<int32, TInlineAllocator<4>>& NotifyIndices = Notifies.Value;
		
		UUAFNotifyHandler* Handler = Cast<UUAFAnimNotify>(NotifyClass->GetDefaultObject())->Handler;
		for (int32 NotifyIndex : FilterNotifies(PendingPointEntries, NotifyIndices, Handler->GetFilterMode()))
		{
			FUAFNotifyDispatchEntry& Entry = PendingPointEntries[NotifyIndex];
			const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
			UUAFAnimNotify* UAFNotify = Cast<UUAFAnimNotify>(NotifyEvent->Notify);

			if (Handler->GetFilterMode() == EUAFNotifyFilterMode::DebounceHighestWeight || Handler->GetFilterMode() == EUAFNotifyFilterMode::DebounceMostRecentlyActive)
			{
				// Suppress refires in the window unless on the same anim (Ex: To avoid filtering intended repeats fires on something like a tap dance).
				FDebounceState& State = DebounceStateByClass.FindOrAdd(NotifyClass);
				const bool bWithinWindow = State.bHasFired && (AccumulatedTime - State.LastFireTime) < Handler->GetDebounceTime();
				const bool bSameAnim = State.LastFiredAnim.Get() == Entry.SourceAnim;
				if (bWithinWindow && !bSameAnim)
				{
					continue;
				}

				State.bHasFired = true;
				State.LastFireTime = AccumulatedTime;
				State.LastFiredAnim = Entry.SourceAnim;
			}

			// Each point fire is its own instance
			Entry.Ref.SetNotifyInstanceID(++NextNotifyInstanceId);

			// Inline handlers get the live evaluated pose for bone-label reads.
			FUAFNotifyPayload Payload = BuildPayload(*NotifyEvent, Entry, UAFNotify, NotifyEvent->GetDuration(), InDeltaTime, CurrentEvaluationContext);
			DispatchHandler(InModuleInstance, UAFNotify->Handler, FRigUnit_HandleNotify::EventName, Payload);
		}
	}
}

void FUAFNotifyDispatcherComponent::HandleSpans(FAnimNextModuleInstance& InModuleInstance, float InDeltaTime)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Notify;

	// Group span notifies by class. Below-threshold entries are dropped.
	TMap<const UClass*, TArray<int32, TInlineAllocator<4>>, TInlineSetAllocator<4>> NotifiesByClass;
	for (int32 Index = 0; Index < PendingSpanEntries.Num(); ++Index)
	{
		FUAFNotifyDispatchEntry& Entry = PendingSpanEntries[Index];
		const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
		const UUAFAnimNotifyState* UAFNotifyState = NotifyEvent ? Cast<UUAFAnimNotifyState>(NotifyEvent->NotifyStateClass.Get()) : nullptr;

		if (UAFNotifyState && UAFNotifyState->Handler && MeetsTriggerWeight(Entry))
		{
			NotifiesByClass.FindOrAdd(UAFNotifyState->GetClass()).Add(Index);
		}
	}

	// Helper to make span event dispatch a one liner
	auto DispatchSpan = [this, &InModuleInstance, InDeltaTime](const FAnimNotifyEvent& InEvent, const FUAFNotifyDispatchEntry& InEntry, FName InEventName)
	{
		UUAFAnimNotifyState* UAFNotifyState = Cast<UUAFAnimNotifyState>(InEvent.NotifyStateClass);
		if (UAFNotifyState && UAFNotifyState->Handler)
		{
			FUAFNotifyPayload Payload = BuildPayload(InEvent, InEntry, UAFNotifyState, InEvent.GetDuration(), InDeltaTime, CurrentEvaluationContext);
			DispatchHandler(InModuleInstance, UAFNotifyState->Handler, InEventName, Payload);
		}
	};

	for (const TPair<const UClass*, TArray<int32, TInlineAllocator<4>>>& Group : NotifiesByClass)
	{
		const UClass* NotifyClass = Group.Key;
		const UUAFNotifyHandler* Handler = Cast<UUAFAnimNotifyState>(NotifyClass->GetDefaultObject())->Handler;

		// Continue compares span identity by class - only meaningful for filtered modes (Non FireAll).
		const bool bFireAll = Handler->GetFilterMode() == EUAFNotifyFilterMode::FireAll;
		const bool bBeginPerClass = !bFireAll && Handler->GetStateSwitchBehavior() == EUAFNotifyStateSwitchBehavior::Continue;

		// Filtered modes fire one winner per class per frame - skip if an earlier node already did this class.
		if (!bFireAll && CurrentNotifySpanClasses.Contains(NotifyClass))
		{
			// @TODO: Right now this model implies that for filtered spans, we get 1 begin / tick per frame per class.
			// Initial survey of use cases is no one-size fits all solution here. In future add enum to support
			// custom-filter based N begins / ticks per class. Ex: SetVariable (1 class, needs custom filter).
			continue;
		}

		for (int32 NotifyIndex : FilterNotifies(PendingSpanEntries, Group.Value, Handler->GetFilterMode()))
		{
			FUAFNotifyDispatchEntry& Entry = PendingSpanEntries[NotifyIndex];
			const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();

			// Within-frame dedup: a span of this class already handled this frame.
			if (FindSpan(CurrentAnimNotifySpans, *NotifyEvent))
			{
				continue;
			}

			// Reuse this span's id from the previous set if still active, else mint a fresh one.
			const FUAFNotifyDispatchEntry* PreviousSpan = FindSpan(PreviousAnimNotifySpans, *NotifyEvent);
			Entry.Ref.SetNotifyInstanceID(PreviousSpan && PreviousSpan->Ref.GetNotifyInstanceID() != INDEX_NONE
				? PreviousSpan->Ref.GetNotifyInstanceID() : ++NextNotifyInstanceId);

			// Fire Begin based on if span active last frame, and based on StateSwitchBehavior
			const bool bDispatchBegin = bBeginPerClass ? !PreviousNotifySpanClasses.Contains(NotifyClass) : !FindSpan(PreviousAnimNotifySpans, *NotifyEvent);
			if (bDispatchBegin)
			{
				DispatchSpan(*NotifyEvent, Entry, FRigUnit_HandleNotifyBegin::EventName);
			}

			// Fire Tick
			DispatchSpan(*NotifyEvent, Entry, FRigUnit_HandleNotifyTick::EventName);

			// Capture current spans for future begin tests. Moved to previous in OnEndExecution.
			CurrentAnimNotifySpans.Add(Entry);
		}

		if (!bFireAll)
		{
			// Fire all does not participate in per-class filtering
			CurrentNotifySpanClasses.Add(NotifyClass);
		}
	}
}

void FUAFNotifyDispatcherComponent::OnEndExecution(float InDeltaTime)
{
	using namespace UE::UAF;

	// Nothing queued this frame, nothing active now / last frame, and no predicted look-ahead to publish or clear.
	bool bLegacyNotifiesEmpty = NotifyQueue.AnimNotifies.IsEmpty();
	bool bNotifySpansEmpty = PreviousAnimNotifySpans.IsEmpty() && CurrentAnimNotifySpans.IsEmpty() && PredictedAnimNotifySpans.IsEmpty();
	bool bNotifyPointsEmpty = PredictedAnimNotifyPoints.IsEmpty();
	bool bPredictedNotifiesEmpty = PendingPredictedSpanEntries.IsEmpty() && PendingPredictedPointEntries.IsEmpty();

	if (bLegacyNotifiesEmpty && bNotifySpansEmpty && bNotifyPointsEmpty && bPredictedNotifiesEmpty)
	{
		return;
	}

	FAnimNextModuleInstance& ModuleInstance = GetModuleInstance();

	TSharedPtr<FNotifyQueueDispatchEvent> NotifyQueueDispatchEvent;
	if (SkeletalMeshComponent != nullptr)
	{
		NotifyQueueDispatchEvent = MakeTraitEvent<FNotifyQueueDispatchEvent>();
		NotifyQueueDispatchEvent->WeakSkeletalMeshComponent = SkeletalMeshComponent;
		NotifyQueueDispatchEvent->DeltaSeconds = InDeltaTime;
	}

	NotifyQueue.PredictedLODLevel = SkeletalMeshComponent ? SkeletalMeshComponent->GetPredictedLODLevel() : 0;

	RouteLegacyNotifies(ModuleInstance, NotifyQueueDispatchEvent.Get(), InDeltaTime);
	HandleSpanEnds(ModuleInstance, NotifyQueueDispatchEvent.Get(), InDeltaTime);

	// Swap active sets for next frame.
	PreviousAnimNotifySpans = MoveTemp(CurrentAnimNotifySpans);
	CurrentAnimNotifySpans.Reset();
	PreviousNotifySpanClasses = MoveTemp(CurrentNotifySpanClasses);
	CurrentNotifySpanClasses.Reset();

	// Swap predicted spans / points for next frame.
	PredictedAnimNotifySpans = MoveTemp(PendingPredictedSpanEntries);
	PendingPredictedSpanEntries.Reset();
	PredictedAnimNotifyPoints = MoveTemp(PendingPredictedPointEntries);
	PendingPredictedPointEntries.Reset();

	if (NotifyQueueDispatchEvent.IsValid())
	{
		ModuleInstance.QueueOutputTraitEvent(NotifyQueueDispatchEvent);
	}
	NotifyQueue.AnimNotifies.Reset();
}

void FUAFNotifyDispatcherComponent::RouteLegacyNotifies(FAnimNextModuleInstance& InModuleInstance, UE::UAF::FNotifyQueueDispatchEvent* InQueueEvent, float InDeltaTime)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Notify;

	// Route this frame's queued engine notifies (legacy ABP path). 
	for (int32 Index = 0; Index < NotifyQueue.AnimNotifies.Num(); Index++)
	{
		const FAnimNotifyEvent* AnimNotifyEvent = NotifyQueue.AnimNotifies[Index].GetNotify();
		if (AnimNotifyEvent == nullptr)
		{
			continue;
		}

		if (AnimNotifyEvent->NotifyStateClass)
		{
			const FUAFNotifyDispatchEntry* PreviousSpan = FindSpan(PreviousAnimNotifySpans, *AnimNotifyEvent);
			const bool bWasActive = PreviousSpan != nullptr;
			NotifyQueue.AnimNotifies[Index].SetNotifyInstanceID(PreviousSpan && PreviousSpan->Ref.GetNotifyInstanceID() != INDEX_NONE
				? PreviousSpan->Ref.GetNotifyInstanceID() : ++NextNotifyInstanceId);

			FUAFNotifyDispatchEntry& NewEntry = CurrentAnimNotifySpans.AddDefaulted_GetRef();
			NewEntry.Ref = NotifyQueue.AnimNotifies[Index];
			NewEntry.Ref.SetNotify(AnimNotifyEvent);

			if (InQueueEvent != nullptr)
			{
#if WITH_EDITOR
				// Prevent firing notifies in animation editors if requested
				if (InModuleInstance.GetWorldType() != EWorldType::EditorPreview || AnimNotifyEvent->NotifyStateClass->ShouldFireInEditor())
#endif
				{
					if (!bWasActive)
					{
						InQueueEvent->EventsToBegin.Add(NotifyQueue.AnimNotifies[Index]);
					}
					InQueueEvent->EventsToTick.Add(NotifyQueue.AnimNotifies[Index]);
				}
			}
		}
		else
		{
			NotifyQueue.AnimNotifies[Index].SetNotifyInstanceID(++NextNotifyInstanceId);
			HandleNotifyPoint(InDeltaTime, InQueueEvent, NotifyQueue.AnimNotifies[Index]);
		}
	}
}

void FUAFNotifyDispatcherComponent::HandleSpanEnds(FAnimNextModuleInstance& InModuleInstance, UE::UAF::FNotifyQueueDispatchEvent* InQueueEvent, float InDeltaTime)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Notify;

	// Get output pose for end of frame dispatch - there is no live evaluated pose at end of frame.
	FUAFNotifyEvaluationContext RetainedContext;
	if (FUAFSystemOutputComponent* OutputComponent = InModuleInstance.TryGetComponent<FUAFSystemOutputComponent>())
	{
		RetainedContext.Pose = const_cast<FAnimNextGraphLODPose*>(&OutputComponent->GetCurrentPose());
	}
	if (const FUAFAbstractSkeletonBindingComponent* BindingComponent = InModuleInstance.TryGetComponent<FUAFAbstractSkeletonBindingComponent>())
	{
		RetainedContext.LabelBinding = BindingComponent->GetLabelBinding();
	}

	for (const FUAFNotifyDispatchEntry& PrevEntry : PreviousAnimNotifySpans)
	{
		// Check if this previously active span is still active
		const FAnimNotifyEvent* PrevEvent = PrevEntry.Ref.GetNotify();
		if (PrevEvent == nullptr || PrevEvent->NotifyStateClass == nullptr)
		{
			continue;
		}
		if (FindSpan(CurrentAnimNotifySpans, *PrevEvent))
		{
			continue;
		}

		// A span active last frame but not this frame has ended, fire end events.
		if (UUAFAnimNotifyState* UAFNotifyState = Cast<UUAFAnimNotifyState>(PrevEvent->NotifyStateClass))
		{
			if (UAFNotifyState->Handler == nullptr)
			{
				continue;
			}

			// With "Continue" switch behavior we don't end / begin if a notify class was active but it's winning instance changed
			if (UAFNotifyState->Handler->GetStateSwitchBehavior() == EUAFNotifyStateSwitchBehavior::Continue
				&& CurrentNotifySpanClasses.Contains(UAFNotifyState->GetClass()))
			{
				continue;
			}

			FUAFNotifyPayload Payload = BuildPayload(*PrevEvent, PrevEntry, UAFNotifyState, PrevEvent->GetDuration(), InDeltaTime, RetainedContext);
			DispatchHandler(InModuleInstance, UAFNotifyState->Handler, FRigUnit_HandleNotifyEnd::EventName, Payload);

			// The span is over: retire any spawn request it left unclaimed. 
			const int32 EndedNotifyInstanceId = PrevEntry.Ref.GetNotifyInstanceID();
			if (!PendingModifierSpawns.IsEmpty() && EndedNotifyInstanceId != INDEX_NONE)
			{
				PendingModifierSpawns.RemoveAll([EndedNotifyInstanceId](const FUAFNotifyModifierSpawnRequest& Request)
				{
					return Request.SpanIdentity.GetNotifyInstanceID() == EndedNotifyInstanceId;
				});
			}
		}
		else if (InQueueEvent != nullptr)
		{
#if WITH_EDITOR
			// Prevent firing notifies in animation editors if requested
			if (InModuleInstance.GetWorldType() != EWorldType::EditorPreview || PrevEvent->NotifyStateClass->ShouldFireInEditor())
#endif
			{
				// Legacy ABP notify-state End.
				InQueueEvent->EventsToEnd.Add(PrevEntry.Ref);
			}
		}
	}
}

void FUAFNotifyDispatcherComponent::HandleNotifyPoint(float InDeltaTime, UE::UAF::FNotifyQueueDispatchEvent* InDispatcher, const FAnimNotifyEventReference& EventReference)
{
	// This is for non 'state' anim notifies.
	const FAnimNotifyEvent* AnimNotifyEvent = EventReference.GetNotify();
	if (AnimNotifyEvent && (AnimNotifyEvent->NotifyStateClass == nullptr))
	{
		FAnimNextModuleInstance& ModuleInstance = GetModuleInstance();
		if (InDispatcher != nullptr && AnimNotifyEvent->Notify != nullptr)
		{
#if WITH_EDITOR
			// Prevent firing notifies in animation editors if requested
			if (ModuleInstance.GetWorldType() != EWorldType::EditorPreview || AnimNotifyEvent->Notify->ShouldFireInEditor())
#endif
			{
				InDispatcher->EventsToNotify.Add(EventReference);
			}
		}
		else if (AnimNotifyEvent->NotifyName != NAME_None)
		{
			// Named notifies can be handled by a custom module event on our worker thread, no need to queue
			ModuleInstance.RunScriptEventByName(AnimNotifyEvent->NotifyName, InDeltaTime);
		}
	}
}

namespace UE::UAF
{
	template<typename TriggerFunc>
	static void TriggerEventFunc(const TArray<FAnimNotifyEventReference>& InEvents, TriggerFunc InTriggerFunc)
	{
		for (const FAnimNotifyEventReference& EventReference : InEvents)
		{
			const FAnimNotifyEvent* AnimNotifyEvent = EventReference.GetNotify();
			if (AnimNotifyEvent == nullptr)
			{
				continue;
			}

			InTriggerFunc(AnimNotifyEvent, EventReference);
		}
	}

	void FNotifyQueueDispatchEvent::Execute() const
	{
		USkeletalMeshComponent* SkeletalMeshComponent = WeakSkeletalMeshComponent.Get();
		if (SkeletalMeshComponent == nullptr)
		{
			return;
		}

		// Order of dispatch here mimics that of UAnimInstance::TriggerAnimNotifies

		// Triggers...
		TriggerEventFunc(EventsToNotify, [SkeletalMeshComponent](const FAnimNotifyEvent* InAnimNotifyEvent, const FAnimNotifyEventReference& InEventReference)
			{
				check(InAnimNotifyEvent->Notify);
				InAnimNotifyEvent->Notify->Notify(SkeletalMeshComponent, Cast<UAnimSequenceBase>(InAnimNotifyEvent->Notify->GetOuter()), InEventReference);
			});

		// Ends...
		TriggerEventFunc(EventsToEnd, [SkeletalMeshComponent](const FAnimNotifyEvent* InAnimNotifyEvent, const FAnimNotifyEventReference& InEventReference)
			{
				check(InAnimNotifyEvent->NotifyStateClass);
				InAnimNotifyEvent->NotifyStateClass->NotifyEnd(SkeletalMeshComponent, Cast<UAnimSequenceBase>(InAnimNotifyEvent->NotifyStateClass->GetOuter()), InEventReference);
			});

		// Begins...
		TriggerEventFunc(EventsToBegin, [SkeletalMeshComponent](const FAnimNotifyEvent* InAnimNotifyEvent, const FAnimNotifyEventReference& InEventReference)
			{
				check(InAnimNotifyEvent->NotifyStateClass);
				InAnimNotifyEvent->NotifyStateClass->NotifyBegin(SkeletalMeshComponent, Cast<UAnimSequenceBase>(InAnimNotifyEvent->NotifyStateClass->GetOuter()), InAnimNotifyEvent->GetDuration(), InEventReference);
			});

		// Ticks...
		TriggerEventFunc(EventsToTick, [SkeletalMeshComponent, DeltaSeconds = DeltaSeconds](const FAnimNotifyEvent* InAnimNotifyEvent, const FAnimNotifyEventReference& InEventReference)
			{
				check(InAnimNotifyEvent->NotifyStateClass);
				InAnimNotifyEvent->NotifyStateClass->NotifyTick(SkeletalMeshComponent, Cast<UAnimSequenceBase>(InAnimNotifyEvent->NotifyStateClass->GetOuter()), DeltaSeconds, InEventReference);
			});
	}
}
