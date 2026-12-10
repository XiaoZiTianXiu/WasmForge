// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNext_LODPose.h"
#include "Graph/UAFSystemOutputFilter.h"
#include "Module/UAFModuleInstanceComponent.h"

#include "UAFSystemOutputComponent.generated.h"

#define UE_API UAF_API

struct FRigUnit_UAFWriteSystemOutput;
class UMeshEntityComponentImpl_Skinned;
class FEntitySkeletalAnimationModule;
struct FUAFSystemOutputComponent;
class UUAFComponent;
struct FUAFValueBundle;

namespace UE::UAF
{
struct FVirtualValueBundle_SystemOutput;
struct FSystemReference;
class ISystemOutputAdapter;
}

namespace UE::UAF::Tests
{
struct FUAFSystemTests;
struct FUAFControlRigNodeTests;
struct FUAFSystemOutputComponentTests;
struct FUAFSystemOutputReferencePoseTests;
}

struct FUAFNotifyHandlerPipelineTests;
struct FUAFImmediateNotifyTests;
struct FUAFAnimNodeEvalCQTests;

// System component used to identify output values
USTRUCT()
struct FUAFSystemOutputComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Get the refpose for the mesh we are bound to
	const FAnimNextGraphReferencePose& GetRefPose() const
	{
		return RefPose;
	}

	// Endpoint used by UUAFComponent::GetBoneTransformWorld so that for external systems (Niagara, etc),
	// can resolve UAF bone label bindings against UAF components
	const FAnimNextGraphLODPose& GetCurrentPose() const
	{
		return Pose;
	}

	// Current Pose serial number. Updated once per anim end tick, used by scenegraph for isolated motion vector updates
	uint32 GetCurrentPoseSerialNumber() const
	{
		return CurrentPoseSerialNumber;
	}

	// Previous Pose serial number. Updated once per anim end tick, used by scenegraph for isolated motion vector updates
	uint32 GetPreviousPoseSerialNumber() const
	{
		return PreviousPoseSerialNumber;
	}

	// Get the LOD we are currently outputting as
	int32 GetLOD() const
	{
		return LOD;
	}

	// Get the mesh we are currently outputting to
	USkeletalMesh* GetSkeletalMesh() const
	{
		return Mesh;
	}

	// Get the legacy mesh component we are currently outputting to
	USkeletalMeshComponent* GetSkeletalMeshComponent() const
	{
		return MeshComponent;
	}

	// Function used to callback into
	using FReadOutputFunc = TFunctionRef<void(uint32 InSerialNumber, const FAnimNextGraphLODPose& InPose, const FAnimNextGraphReferencePose& InRefPose)>;

	// Helper function used to remap a LOD pose to the output pose's refpose
	// Temporary until the value runtime is ready. Returns false, leaving the output untouched, when either
	// pose has no reference pose.
	UE_API bool RemapLODPoseToOutput(const FAnimNextGraphLODPose& InInputPose, FAnimNextGraphLODPose& InOutputPose);

	// Installs a filter that may replace the pose this system writes. See UE::UAF::AddSystemOutputFilter.
	UE_API UE::UAF::FSystemOutputFilterHandle AddOutputFilter(UE::UAF::ISystemOutputFilter* InOutputFilter, int32 InPriority);

	// Removes a filter this component installed. Does nothing for an invalid or already removed handle.
	UE_API void RemoveOutputFilter(UE::UAF::FSystemOutputFilterHandle InHandle);

private:
	// FUAFModuleInstanceComponent interface
	UE_API virtual void OnBeginExecution(float InDeltaTime) override;
	UE_API virtual void OnEndExecution(float InDeltaTime) override;

	// Write the output
	// @param    InValue    The value to write
	void WriteOutput(const FUAFValueBundle& InValue);

	// Generate the pose etc. for rendering by a mesh.
	// If the serial numbers differ, a callback to the InFunction occurs, otherwise the call is skipped.
	// If the supplied serial number matches the one held in this component, then the pose is assumed to have not been written, so no work needs to occur
	// If the serial number supplied is zero, then the GenerateRenderData call will always be made
	// InFunction can also be skipped if other invariants are not satisfied (e.g. no valid pose written, null or mismatched mesh)
	// @param    InSerialNumber    The current serial number that the reader holds
	// @param    InFunction        Function that will be called if conditions are met
	// @return true if the read was successful (i.e. the serial numbers were mismatched and a valid pose was written)
	UE_API bool GenerateRenderData(uint32 InSerialNumber, FReadOutputFunc InFunction) const;

	// Read the output value etc. for internal UAF use
	// If the serial numbers differ, a callback to the InFunction occurs, otherwise the call is skipped.
	// If the supplied serial number matches the one held in this component, then the pose is assumed to have not been written, so no work needs to occur
	// If the serial number supplied is zero, then the GenerateRenderData call will always be made
	// InFunction is also skipped if no valid pose has been written
	// @param    InSerialNumber    The current serial number that the reader holds
	// @param    InFunction        Function that will be called if conditions are met
	// @return true if the read was successful (i.e. the serial numbers were mismatched and a valid pose was written)
	UE_API bool ReadOutput(uint32 InSerialNumber, FReadOutputFunc InFunction) const;

	// Refreshes the copy of Pose that a reader keeps between reads.
	// The copy points to its reference pose with a raw pointer.
	// While Pose is not valid, clears the copy, because this component can release the reference pose of the copy.
	// @param    InOutSerialNumber    The serial number of the copy, or zero if the reader has no copy.
	// @param    InOutPose            The copy of Pose.
	// @return true if this call copied Pose.
	// A copy that already has the serial number of the last write is not copied again.
	UE_API bool RefreshPoseCopy(uint32& InOutSerialNumber, FAnimNextGraphLODPose& InOutPose) const;

	// Called to bind this component to a specific system output adapter (e.g. mesh component)
	UE_API void BindSystemOutputAdapter(UE::UAF::ISystemOutputAdapter& InSystemOutputAdapter);

	// Unbinds from any system output adapter we are currently bound to
	UE_API void UnbindSystemOutputAdapter();

	// Sets the reference pose of the output.
	// When Pose uses the current reference pose and PreviousReferencePose is empty, moves the current handle to PreviousReferencePose.
	// OnBeginExecution releases PreviousReferencePose after a write leaves a valid Pose on another reference pose.
	// When Pose uses the current reference pose and PreviousReferencePose holds another pose, sets Pose.LODPose.RefPose to nullptr.
	// Pose then stays invalid until a write with a valid reference pose prepares it.
	// Call SetReferencePose only after the release check at the start of OnBeginExecution.
	void SetReferencePose(UE::UAF::FDataHandle&& InReferencePose);

private:
	friend FRigUnit_UAFWriteSystemOutput;
	friend UMeshEntityComponentImpl_Skinned;
	friend FEntitySkeletalAnimationModule;
	friend UE::UAF::FVirtualValueBundle_SystemOutput;
	friend UUAFComponent;
	friend UE::UAF::Tests::FUAFSystemTests;
	friend UE::UAF::Tests::FUAFControlRigNodeTests;
	friend UE::UAF::Tests::FUAFSystemOutputComponentTests;
	friend UE::UAF::Tests::FUAFSystemOutputReferencePoseTests;
	friend struct UE::UAF::FSystemReference;
	friend struct ::FUAFNotifyHandlerPipelineTests;
	friend struct ::FUAFImmediateNotifyTests;
	friend struct ::FUAFAnimNodeEvalCQTests;

	// The output pose that was written this time around
	FAnimNextGraphLODPose Pose;

	// The mesh we use to determine the final pose format
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> Mesh;

	// Legacy skeletal mesh component, if any
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> MeshComponent;

	// Refpose generated from the mesh
	UPROPERTY(Transient)
	FAnimNextGraphReferencePose RefPose;

	// The old reference pose, while Pose still uses it.
	// Pose points to its reference pose with a raw pointer, and other systems can read Pose until a write prepares it for the new reference pose.
	UE::UAF::FDataHandle PreviousReferencePose;

	// Adapter to use for output
	UE::UAF::ISystemOutputAdapter* SystemOutputAdapter = nullptr;

	struct FOutputFilterEntry
	{
		UE::UAF::ISystemOutputFilter* Filter = nullptr;
		int32 Priority = 0;
		uint32 Id = 0;
	};

	// Filters that replace the pose before it reaches the adapter, in the order they run
	TArray<FOutputFilterEntry> OutputFilters;

	// The id the next installed filter is given. Never zero, which marks an invalid handle.
	uint32 NextOutputFilterId = 1;

	// The LOD that our system is running at this tick
	int32 LOD = 0;

	// Serial number updated each time we write the output
	uint32 WriteSerialNumber = 0;

	// Serial number for required bones
	uint32 CurrentRequiredBonesSerial = 0;

	// Legacy flag for skeletal mesh components. Used to ensure previous and final pose are as expected for motion vectors.
	bool bHasWrittenThisFrame = false;

	// Legacy snapshot of last frame's final pose for skeletal mesh components.
	// Used for motion vector consistency against multiple UAF graph writes (Ex: Write Root Motion for Mover).
	TArray<FTransform> PreviousPoseSnapshot;

	// Current pose serial number. Used for scene graph motion vectors. Updated once per anim end tick.
	uint32 CurrentPoseSerialNumber = 0;

	// Previous pose serial number. Used for scene graph motion vectors. Updated once per anim end tick.
	uint32 PreviousPoseSerialNumber = 0;
};

#undef UE_API