// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverMixerProvider.h"

#include "Backends/MoverBackendLiaison.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "MoverComponent.h"
#include "MoverTypes.h"
#include "ReferencePose.h"
#include "TransformArray.h"
#include "TransformArrayOperations.h"
#include "UAFMoverLog.h"
#include "UAFMoverMixer.h"
#include "UAFMoverSnapshotSyncExtension.h"
#include "UAFMoverSyncStateSyncExtension.h"
#include "UAFMoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFMoverMixerProvider)

namespace UE::UAF::Mover
{
	static bool bDrawStepPose = false;
	static FAutoConsoleVariableRef CVarDrawStepPose(
		TEXT("UAFMover.Debug.DrawStepPose"),
		bDrawStepPose,
		TEXT("Draws the pose the Mover step produced, as interpolated on the game thread, at the actor's skeletal mesh transform."));

	static UUAFComponent* FindUAFComponent(const AActor& Owner, FName ComponentName)
	{
		if (ComponentName.IsNone())
		{
			return Owner.FindComponentByClass<UUAFComponent>();
		}
		TInlineComponentArray<UUAFComponent*> Candidates(&Owner);
		UUAFComponent* const* Found = Candidates.FindByPredicate([ComponentName](const UUAFComponent* Candidate) { return Candidate->GetFName() == ComponentName; });
		return Found ? *Found : nullptr;
	}
}

TSharedPtr<FMovementMixer> UUAFMoverMixerProvider::CreateMixer(UMoverComponent& Mover)
{
	AActor* Owner = Mover.GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	TArray<FUAFMoverGraphSelection> Selections = Graphs;
	if (Selections.IsEmpty())
	{
		Selections.AddDefaulted();
	}

	// Each selected graph is bound in the mover component's extension data under its id
	FUAFMoverExtensionData Data;
	if (const FUAFMoverExtensionData* Existing = Mover.FindSimulationExtensionData<FUAFMoverExtensionData>())
	{
		Data = *Existing;
	}
	for (const FUAFMoverGraphSelection& Selection : Selections)
	{
		UUAFComponent* UAF = UE::UAF::Mover::FindUAFComponent(*Owner, Selection.UAFComponentName);
		if (!UAF)
		{
			UE_LOGF(LogUAFMover, Warning, "%ls: UAF Mover Mixer needs a UUAFComponent%ls on the actor; that graph is not driven from the step.",
				*GetNameSafe(Owner),
				Selection.UAFComponentName.IsNone() ? TEXT("") : *FString::Printf(TEXT(" named '%s'"), *Selection.UAFComponentName.ToString()));
			continue;
		}

		const FName GraphId = Selection.GraphId.IsNone() ? UAF->GetFName() : Selection.GraphId;
		FUAFMoverGraphBinding* Binding = Data.FindGraph(GraphId);
		if (!Binding)
		{
			Binding = &Data.Graphs.AddDefaulted_GetRef();
			Binding->GraphId = GraphId;
		}
		Binding->Component = UAF;
		Binding->EventName = FinalizeMoveMixEventName;
		Binding->ContextParameterName = ContextParameterName;

		FBoundGraph& Bound = BoundGraphs.AddDefaulted_GetRef();
		Bound.GraphId = GraphId;
		Bound.Component = UAF;

		if (!EventOrderedAfterApplyState.IsNone())
		{
			const FMoverTickFunctionRef ApplyStateTick = Mover.FindTickFunction(EMoverTickPhase::ApplyState);
			if (ApplyStateTick.IsValid())
			{
				UAF->AddPrerequisite(ApplyStateTick.Owner, *ApplyStateTick.TickFunction, EventOrderedAfterApplyState);
				Bound.OrderedTickOwner = ApplyStateTick.Owner;
				Bound.OrderedTickFunction = ApplyStateTick.TickFunction;
			}
			else
			{
				UE_LOGF(LogUAFMover, Warning, "%ls: Mover backend exposes no ApplyState tick; UAF event '%ls' was not ordered after it.", *GetNameSafe(Owner), *EventOrderedAfterApplyState.ToString());
			}
		}
	}

	if (BoundGraphs.IsEmpty())
	{
		return nullptr;
	}

	Mover.SetSimulationExtensionData(Data);
	// Writes the step's graph snapshots into the frame's sync state under UAFMover.SnapshotInSyncState; the mixer's
	// final mix has no writable end state, the post-step point does
	Mover.AddSimulationExtension(UE::UAF::Mover::SnapshotSyncExtensionName, MakeShared<FUAFMoverSnapshotSyncExtension>());
	// Carries the runner state through the sync state on hosts that keep it there; a no-op on the others
	Mover.AddSimulationExtension(UE::UAF::Mover::SyncStateSyncExtensionName, MakeShared<FUAFMoverSyncStateSyncExtension>());
	for (UScriptStruct* StateType : { FUAFMoverGraphStepResults::StaticStruct(), FUAFMoverGraphSnapshot::StaticStruct(), FUAFMoverTrajectoryHistory::StaticStruct() })
	{
		const bool bPersisted = Mover.PersistentSyncStateDataTypes.ContainsByPredicate([StateType](const FMoverDataPersistence& Entry) { return Entry.RequiredType == StateType; });
		if (!bPersisted)
		{
			Mover.PersistentSyncStateDataTypes.Add(FMoverDataPersistence(StateType, /* bShouldCopyBetweenFrames = */ true));
		}
	}
	OutputHandle = Mover.OnAdditionalSimulationOutput.AddUObject(this, &UUAFMoverMixerProvider::HandleAdditionalSimulationOutput);

	TSharedRef<FUAFMoverMixer> Mixer = MakeShared<FUAFMoverMixer>();
	Mixer->PredictionSteps = TrajectorySteps;
	Mixer->PredictionSecondsPerStep = TrajectorySecondsPerStep;
	return Mixer;
}

void UUAFMoverMixerProvider::OnMixerRemoved(UMoverComponent& Mover)
{
	// Drop this provider's bindings; the last binding out takes the data with it
	if (const FUAFMoverExtensionData* Existing = Mover.FindSimulationExtensionData<FUAFMoverExtensionData>())
	{
		FUAFMoverExtensionData Data = *Existing;
		for (const FBoundGraph& Bound : BoundGraphs)
		{
			Data.Graphs.RemoveAll([&Bound](const FUAFMoverGraphBinding& Binding) { return Binding.GraphId == Bound.GraphId; });
		}
		if (Data.Graphs.IsEmpty())
		{
			Mover.RemoveSimulationExtensionData(FUAFMoverExtensionData::StaticStruct());
		}
		else
		{
			Mover.SetSimulationExtensionData(Data);
		}
	}
	Mover.OnAdditionalSimulationOutput.Remove(OutputHandle);
	OutputHandle.Reset();
	Mover.RemoveSimulationExtension(UE::UAF::Mover::SnapshotSyncExtensionName);
	Mover.RemoveSimulationExtension(UE::UAF::Mover::SyncStateSyncExtensionName);

	// The tick ordering is undone from the cached values, since the mover component's backend may already be gone
	for (FBoundGraph& Bound : BoundGraphs)
	{
		UUAFComponent* UAF = Bound.Component.Get();
		UObject* TickOwner = Bound.OrderedTickOwner.Get();
		if (UAF && TickOwner && Bound.OrderedTickFunction)
		{
			UAF->RemovePrerequisite(TickOwner, *Bound.OrderedTickFunction, EventOrderedAfterApplyState);
		}
	}
	BoundGraphs.Reset();
}

void UUAFMoverMixerProvider::HandleAdditionalSimulationOutput(const FMoverTimeStep& TimeStep, const FMoverDataCollection& AdditionalOutputData)
{
	if (!UE::UAF::Mover::bDrawStepPose)
	{
		return;
	}

	const FUAFMoverPose* Pose = AdditionalOutputData.FindDataByType<FUAFMoverPose>();
	if (!Pose || Pose->bIsRefPose || Pose->LODPose.LocalTransforms.Num() == 0 || Pose->LODPose.RefPose == nullptr)
	{
		return;
	}

	const AActor* Owner = GetTypedOuter<AActor>();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	// The pose is local space; accumulate it into mesh space on a copy, then place it where the mesh is
	const TArrayView<const FBoneIndexType> ParentIndices = Pose->LODPose.RefPose->GetLODBoneIndexToParentLODBoneIndexMap(Pose->LODPose.LODLevel);
	UE::UAF::TTransformArray<FDefaultAllocator> MeshSpace = Pose->LODPose.LocalTransforms;
	UE::UAF::ConvertPoseLocalToMeshRotationTranslation(MeshSpace.GetView(), ParentIndices);

	const USkeletalMeshComponent* Mesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	const FTransform ToWorld = Mesh ? Mesh->GetComponentTransform() : Owner->GetActorTransform();

	const FColor PoseColor = Owner->HasAuthority() ? FColor::Red : FColor::Blue;
	const auto View = MeshSpace.GetConstView();
	const int32 NumBones = FMath::Min(View.Num(), ParentIndices.Num());
	for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
	{
		const int32 ParentIndex = ParentIndices[BoneIndex];
		if (ParentIndex < 0 || ParentIndex >= View.Num())
		{
			continue;
		}
		const FVector BonePos   = ToWorld.TransformPosition(View[BoneIndex].GetTranslation());
		const FVector ParentPos = ToWorld.TransformPosition(View[ParentIndex].GetTranslation());
		DrawDebugLine(World, ParentPos, BonePos, PoseColor, /* bPersistentLines = */ false, /* LifeTime = */ -1.0f, /* DepthPriority = */ 0, /* Thickness = */ 1.0f);
	}
}
