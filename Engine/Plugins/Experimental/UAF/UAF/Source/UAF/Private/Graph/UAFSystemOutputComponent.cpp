// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/UAFSystemOutputComponent.h"

#include "AnimationRuntime.h"
#include "ISystemOutputAdapter.h"
#include "ReferencePose.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/AnimNext_LODPose.h"
#include "Graph/UAFSystemOutputFilter.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/ModuleTaskContext.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

void FUAFSystemOutputComponent::OnBeginExecution(float InDeltaTime)
{
	// After a write prepares a valid Pose for the current reference pose, release the old reference pose.
	// While Pose is not valid, ReadOutput does not refresh the copies that readers made of Pose, and those copies can still point to the old reference pose.
	if (PreviousReferencePose.IsValid() && Pose.LODPose.IsValid() && Pose.LODPose.RefPose != PreviousReferencePose.GetPtr<UE::UAF::FReferencePose>())
	{
		PreviousReferencePose = UE::UAF::FDataHandle();
	}

	// Grab all the info we need to run the system this time around & generate/get the reference pose
	if (SystemOutputAdapter != nullptr)
	{
		UE::UAF::ISystemOutputAdapter::FInputData InputData = SystemOutputAdapter->GetInputData();
		USkeletalMesh* OldMesh = Mesh;
		Mesh = InputData.SkeletalMesh;
		MeshComponent = InputData.SkeletalMeshComponent;
		LOD = InputData.LOD;

#if WITH_EDITOR
		// In the editor, the registry drops a pose from its cache when a skeleton hierarchy change makes the pose no longer match its mesh.
		// The inputs then get the new pose that the next request generates.
		// Get the current pose each time, so that the output does not remap between the new pose and an old pose with mesh bone indices that the mesh no longer has.
		const bool bGetReferencePose = true;
#else
		const bool bGetReferencePose = (MeshComponent != nullptr) ? (MeshComponent->GetSkeletalMeshAsset() != OldMesh) : (Mesh != OldMesh);
#endif

		if (MeshComponent)
		{
			if (bGetReferencePose)
			{
				SetReferencePose(UE::UAF::FDataRegistry::Get()->GetOrGenerateReferencePose(MeshComponent));
			}
		}
		else if (Mesh)
		{
			if (bGetReferencePose)
			{
				SetReferencePose(UE::UAF::FDataRegistry::Get()->GetOrGenerateReferencePose(Mesh));
			}
		}
		else
		{
			SetReferencePose(UE::UAF::FDataHandle());
		}
	}
}

void FUAFSystemOutputComponent::SetReferencePose(UE::UAF::FDataHandle&& InReferencePose)
{
	const UE::UAF::FReferencePose* CurrentReferencePose = RefPose.ReferencePose.GetPtrOrNull<UE::UAF::FReferencePose>();
	const UE::UAF::FReferencePose* NewReferencePose = InReferencePose.GetPtrOrNull<UE::UAF::FReferencePose>();
	if (NewReferencePose == CurrentReferencePose)
	{
		return;
	}

	// Pose points to the current reference pose with a raw pointer, and this call replaces the handle to the current reference pose.
	if (CurrentReferencePose != nullptr && Pose.LODPose.RefPose == CurrentReferencePose)
	{
		if (!PreviousReferencePose.IsValid())
		{
			// Readers can read Pose until a write prepares Pose for the new reference pose.
			PreviousReferencePose = MoveTemp(RefPose.ReferencePose);
		}
		else if (Pose.LODPose.RefPose != PreviousReferencePose.GetPtr<UE::UAF::FReferencePose>())
		{
			// OnBeginExecution released PreviousReferencePose before this call if Pose was valid, so Pose is not valid here.
			// ReadOutput and GenerateRenderData give readers only a valid Pose, so no reader copy points to the current reference pose.
			ensure(!Pose.LODPose.IsValid());

			// Clear Pose.LODPose.RefPose, so that Pose does not point to a released reference pose.
			// The next write with a valid reference pose prepares Pose again.
			Pose.LODPose.RefPose = nullptr;
		}
	}

	RefPose.ReferencePose = MoveTemp(InReferencePose);
}

void FUAFSystemOutputComponent::OnEndExecution(float InDeltaTime)
{
	// @TODO: Now that this uses OnEndExecution, end execution order becoems relevant
	// Consider adding in a system that guarantees we end after other compoments. 

	if (bHasWrittenThisFrame)
	{
		// Advance the pose generation once per anim tick that produced output
		// SceneGraph uses this number as a clean +1 motion-vector revision.
		// Wrap-safe: read as delta (0 - 0xFFFFFFFF = 1), so no zero-skip needed.
		PreviousPoseSerialNumber = CurrentPoseSerialNumber++;

		if (SystemOutputAdapter != nullptr)
		{
			SystemOutputAdapter->SignalOutputFinalized(UE::UAF::FModuleTaskContext(GetModuleInstance()));
		}
	}

	bHasWrittenThisFrame = false;
}

void FUAFSystemOutputComponent::WriteOutput(const FUAFValueBundle& InValue)
{
	WriteSerialNumber++;

	// If serial number wrapped, skip zero so client serials that have just been created will always mismatch
	if (WriteSerialNumber == 0)
	{
		WriteSerialNumber++;
	}
	
	bool bWrotePose = false;
	if (InValue.IsRefPose())
	{
		// Laid out for the current reference pose first, since the pose may still be laid out for a previous mesh
		const UE::UAF::FReferencePose* OutputRefPose = RefPose.ReferencePose.GetPtrOrNull<UE::UAF::FReferencePose>();
		if (OutputRefPose != nullptr && Pose.LODPose.RefPose != OutputRefPose)
		{
			Pose.LODPose.PrepareForLOD(*OutputRefPose, OutputRefPose->GetSourceLODLevel(), true, false);
		}

		Pose.LODPose.SetRefPose();
		bWrotePose = OutputRefPose != nullptr && Pose.LODPose.LocalTransformsView.Num() > 0;
	}
	else
	{
		UE::UAF::IVirtualValueBundle& Impl = InValue.GetImplChecked();

		// TODO: Value bundle version of this
		if (const FAnimNextGraphLODPose* ValuePose = Impl.GetLODPose())
		{
			bWrotePose = RemapLODPoseToOutput(*ValuePose, Pose);
		}
	}

	if (!bHasWrittenThisFrame)
	{
		PreviousPoseSnapshot.Reset();
	}

	// Applied before the adapter is signalled, so everything downstream of the write reads the
	// filtered result. Only a newly written pose is filtered.
	if (bWrotePose && !OutputFilters.IsEmpty())
	{
		// A filter may add or remove filters while it runs, so this runs the filters installed when the write
		// began, skipping any removed since. A filter added during the write runs from the next one.
		TArray<uint32, TInlineAllocator<4>> FilterIds;
		for (const FOutputFilterEntry& Entry : OutputFilters)
		{
			FilterIds.Add(Entry.Id);
		}

		for (const uint32 FilterId : FilterIds)
		{
			const FOutputFilterEntry* Entry = OutputFilters.FindByPredicate([FilterId](const FOutputFilterEntry& Candidate) { return Candidate.Id == FilterId; });
			if (Entry != nullptr)
			{
				UE::UAF::ISystemOutputFilter* Filter = Entry->Filter;
				Filter->FilterSystemOutput(UE::UAF::FModuleTaskContext(GetModuleInstance()), Pose, RefPose, LOD, GetModuleInstance().GetExecutingTickGroup());
			}
		}
	}

	if (SystemOutputAdapter != nullptr)
	{
		SystemOutputAdapter->SignalOutputWritten(UE::UAF::FModuleTaskContext(GetModuleInstance()));
	}

	bHasWrittenThisFrame = true;
}

UE::UAF::FSystemOutputFilterHandle FUAFSystemOutputComponent::AddOutputFilter(UE::UAF::ISystemOutputFilter* InOutputFilter, int32 InPriority)
{
	UE::UAF::FSystemOutputFilterHandle Handle;
	if (InOutputFilter == nullptr)
	{
		return Handle;
	}

	Handle.Id = NextOutputFilterId++;
	if (NextOutputFilterId == 0)
	{
		NextOutputFilterId = 1;
	}

	// After every filter of the same priority, so equal priorities run in the order they were added
	int32 InsertIndex = 0;
	while (InsertIndex < OutputFilters.Num() && OutputFilters[InsertIndex].Priority <= InPriority)
	{
		++InsertIndex;
	}

	OutputFilters.Insert(FOutputFilterEntry{ InOutputFilter, InPriority, Handle.Id }, InsertIndex);
	return Handle;
}

void FUAFSystemOutputComponent::RemoveOutputFilter(UE::UAF::FSystemOutputFilterHandle InHandle)
{
	if (InHandle.IsValid())
	{
		OutputFilters.RemoveAll([&InHandle](const FOutputFilterEntry& Entry) { return Entry.Id == InHandle.Id; });
	}
}

bool FUAFSystemOutputComponent::GenerateRenderData(uint32 InSerialNumber, FReadOutputFunc InFunction) const
{
	// Zero serial indicates no valid pose to output, so early out
	if (WriteSerialNumber == 0)
	{
		return false;
	}

	// Always call the read function when the supplied serial is zero, otherwise only call it on mismatched serial numbers
	if (InSerialNumber != 0 && InSerialNumber == WriteSerialNumber)
	{
		return false;
	}

	// A component can register before its mesh is assigned, and the system still writes a pose. With no mesh, there is
	// nothing to render it on.
	if (Mesh == nullptr)
	{
		return false;
	}

	if (SystemOutputAdapter == nullptr)
	{
		return false;
	}

	// Validate that the input we are transmitting matches the expected mesh of the adapter
	// It is the assumed responsibility of client systems to ensure consistency of the mesh across the frame.
	// It may be necessary when switching mesh mid-frame to recreate a new system to perform the work again.
	// Note LOD can vary across the frame due to streaming and unfenced other LOD calculations, so clients must deal with LODs that are
	// inconsistent between OnBeginExecution's GetInputData and this call
	UE::UAF::ISystemOutputAdapter::FInputData InputData = SystemOutputAdapter->GetInputData();
	if (!ensure(InputData.SkeletalMesh == Mesh))
	{
		return false;
	}

	// A non-zero serial only means WriteOutput ran. Either write path can leave an unprepared pose unchanged, and so can a
	// bundle that holds no LOD pose.
	if (!Pose.LODPose.IsValid())
	{
		return false;
	}

	InFunction(WriteSerialNumber, Pose, RefPose);
	return true;
}

bool FUAFSystemOutputComponent::ReadOutput(uint32 InSerialNumber, FReadOutputFunc InFunction) const
{
	// Zero serial indicates no valid pose to output, so early out
	if (WriteSerialNumber == 0)
	{
		return false;
	}

	// Always call the read function when the supplied serial is zero, otherwise only call it on mismatched serial numbers
	if (InSerialNumber != 0 && InSerialNumber == WriteSerialNumber)
	{
		return false;
	}

	// A non-zero serial only means WriteOutput ran. Either write path can leave an unprepared pose unchanged, and so can a
	// bundle that holds no LOD pose.
	if (!Pose.LODPose.IsValid())
	{
		return false;
	}

	InFunction(WriteSerialNumber, Pose, RefPose);
	return true;
}

bool FUAFSystemOutputComponent::RefreshPoseCopy(uint32& InOutSerialNumber, FAnimNextGraphLODPose& InOutPose) const
{
	// While Pose is not valid, ReadOutput does not refresh the copy, and OnBeginExecution can release the reference pose of the copy.
	// This happens to a reader that skips the frame of a write on a new reference pose, when a later write leaves Pose not valid.
	if (!Pose.LODPose.IsValid())
	{
		InOutPose = FAnimNextGraphLODPose();
		InOutSerialNumber = 0;
		return false;
	}

	return ReadOutput(InOutSerialNumber, [&InOutSerialNumber, &InOutPose](uint32 InSerialNumber, const FAnimNextGraphLODPose& InPose, const FAnimNextGraphReferencePose& InRefPose)
	{
		InOutSerialNumber = InSerialNumber;
		InOutPose = InPose;
	});
}

void FUAFSystemOutputComponent::BindSystemOutputAdapter(UE::UAF::ISystemOutputAdapter& InSystemOutputAdapter)
{
	ensure(SystemOutputAdapter == nullptr);	// Should unbind first
	SystemOutputAdapter = &InSystemOutputAdapter;
}

void FUAFSystemOutputComponent::UnbindSystemOutputAdapter()
{
	ensure(SystemOutputAdapter != nullptr);	// Should bind first
	SystemOutputAdapter = nullptr;
}

bool FUAFSystemOutputComponent::RemapLODPoseToOutput(const FAnimNextGraphLODPose& InInputPose, FAnimNextGraphLODPose& InOutputPose)
{
	const UE::UAF::FReferencePose* InputRefPose = InInputPose.LODPose.RefPose;
	const UE::UAF::FReferencePose* OutputRefPose = RefPose.ReferencePose.GetPtrOrNull<UE::UAF::FReferencePose>();
	if (InputRefPose == nullptr || OutputRefPose == nullptr)
	{
		return false;
	}

	if (InputRefPose != OutputRefPose)
	{
		// Cross-skeleton: prepare the output with the target reference pose, then copy/remap via shared pool
		InOutputPose.LODPose.PrepareForLOD(*OutputRefPose, OutputRefPose->GetSourceLODLevel(), true, InInputPose.LODPose.IsAdditive());
		InOutputPose.CopyFrom(InInputPose);
	}
	else
	{
		// Same skeleton: direct copy, no remap needed
		InOutputPose = InInputPose;
	}
	return true;
}

namespace UE::UAF
{
	FSystemOutputFilterHandle AddSystemOutputFilter(FAnimNextModuleInstance& InModuleInstance, ISystemOutputFilter* InFilter, int32 InPriority)
	{
		if (FUAFSystemOutputComponent* OutputComponent = InModuleInstance.TryGetComponent<FUAFSystemOutputComponent>())
		{
			return OutputComponent->AddOutputFilter(InFilter, InPriority);
		}
		return FSystemOutputFilterHandle();
	}

	void RemoveSystemOutputFilter(FAnimNextModuleInstance& InModuleInstance, FSystemOutputFilterHandle InHandle)
	{
		if (FUAFSystemOutputComponent* OutputComponent = InModuleInstance.TryGetComponent<FUAFSystemOutputComponent>())
		{
			OutputComponent->RemoveOutputFilter(InHandle);
		}
	}
}
