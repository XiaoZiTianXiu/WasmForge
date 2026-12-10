// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BoneContainer.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/ConstraintTypes.h"
#include "Physics/ImmediatePhysics/ImmediatePhysicsDeclares.h"
#include "Templates/Function.h"

class UPhysicsAsset;
class UAnimInstance;
class UPrimitiveComponent;
class FPerSolverFieldSystem;
struct FSimSpaceSettings;
struct FComponentSpacePoseContext;
enum class ESimulationSpace : uint8;

// Shared, control-agnostic state and helpers for the immediate-physics anim nodes
// (FAnimNode_RigidBody / RBAN and FAnimNode_RigidBodyWithControl / RBWC). 
namespace UE::Anim::RigidBody
{

//======================================================================================================================
// Maps a required (output) bone to its simulated body and the chain of bones up to its parent body.
struct FOutputBoneData
{
	FOutputBoneData()
		: CompactPoseBoneIndex(INDEX_NONE)
		, CompactPoseParentBoneIndex(INDEX_NONE)
		, BodyIndex(INDEX_NONE)
		, ParentBodyIndex(INDEX_NONE)
	{}

	TArray<FCompactPoseBoneIndex> BoneIndicesToParentBody;
	FCompactPoseBoneIndex CompactPoseBoneIndex;
	FCompactPoseBoneIndex CompactPoseParentBoneIndex;
	int32 BodyIndex; // Index into Bodies - will be the same index as into the joints
	int32 ParentBodyIndex;
};

//======================================================================================================================
// Per-body runtime animation state (velocities transferred from the pose, constraint motion info).
struct FBodyAnimData
{
	FBodyAnimData()
		: TransferedBoneAngularVelocity(ForceInitToZero)
		, TransferedBoneLinearVelocity(ForceInitToZero)
		, LinearXMotion(ELinearConstraintMotion::LCM_Locked)
		, LinearYMotion(ELinearConstraintMotion::LCM_Locked)
		, LinearZMotion(ELinearConstraintMotion::LCM_Locked)
		, LinearLimit(0.0f)
		, RefPoseLength(0.f)
		, bIsSimulated(false)
		, bBodyTransformInitialized(false)
	{}

	// Angular velocity stored as a rotation vector (axis * angle, radians/sec). Note: this was an
	// FQuat in the original RigidBody node; it is now an FVector for both nodes (see
	// FillBodyVelocityFromPose, which uses the shortest-arc rotation vector to avoid wrapping).
	FVector TransferedBoneAngularVelocity;
	FVector TransferedBoneLinearVelocity;

	ELinearConstraintMotion LinearXMotion;
	ELinearConstraintMotion LinearYMotion;
	ELinearConstraintMotion LinearZMotion;
	float LinearLimit;
	// We don't use linear limit but use default length to limit the bodies linear limits are
	// defined per constraint - it can be any two joints that can limit this is just default length
	// of the local space from parent, and we use that info to limit the translation
	float RefPoseLength;

	bool bIsSimulated : 1;
	bool bBodyTransformInitialized : 1;
};

//======================================================================================================================
// A world primitive collected into the simulation as a kinematic actor (for world-geometry collision).
struct FWorldObject
{
	FWorldObject() : ActorHandle(nullptr), LastSeenTick(0), bExpired(false), bNew(true) {}
	FWorldObject(
		ImmediatePhysics::FActorHandle*     InActorHandle,
		int32                               InLastSeenTick,
		TWeakObjectPtr<UPrimitiveComponent> InComponent)
		: Component(InComponent), ActorHandle(InActorHandle), LastSeenTick(InLastSeenTick)
		, bExpired(false), bNew(true) {
	}

	TWeakObjectPtr<UPrimitiveComponent> Component;
	ImmediatePhysics::FActorHandle* ActorHandle;
	int32 LastSeenTick;
	uint8 bExpired : 1;
	uint8 bNew : 1;
};

//======================================================================================================================
// Identifies and updates a kinematic actor representing a cloth collision source in the sim.
struct FClothCollider
{
	FClothCollider(
		ImmediatePhysics::FActorHandle* const           InActorHandle,
		const USkeletalMeshComponent* const             InSkeletalMeshComponent,
		const uint32                                    InBoneIndex)
		: ActorHandle(InActorHandle)
		, SkeletalMeshComponent(InSkeletalMeshComponent)
		, BoneIndex(InBoneIndex)
	{}

	ImmediatePhysics::FActorHandle* ActorHandle; // Identifies the physics actor in the sim.
	TWeakObjectPtr<const USkeletalMeshComponent> SkeletalMeshComponent; // Parent skeleton.
	uint32 BoneIndex; // Bone within parent skeleton that drives the physics actor's transform.
};

//======================================================================================================================
// Tracks the simulation-space transform across frames so velocity/acceleration of the space can be
// derived. Both nodes embed one of these and pass it to the sim-space helpers below.
struct FSimSpaceMotionState
{
	FTransform PreviousSimulationSpaceTransform = FTransform::Identity;
	FTransform PreviousPreviousSimulationSpaceTransform = FTransform::Identity;
	float PreviousDt = 1.0f / 30.0f;
};

//======================================================================================================================
// Simulation-space helpers (for logic shared between RBAN and RBWC).
//======================================================================================================================

// Seeds the motion-state transforms from the current simulation space (called on reset/init).
ANIMGRAPHRUNTIME_API void InitSimulationSpace(
	FSimSpaceMotionState& MotionState,
	const ESimulationSpace SimulationSpace,
	const FTransform&      ComponentToWorld,
	const FTransform&      BoneToComponent);

// Computes the simulation space's linear/angular velocity and acceleration (in simulation space)
// from the motion of the space across frames, applying the FSimSpaceSettings clamping/scaling.
// Updates MotionState's cached transforms for the next frame.
ANIMGRAPHRUNTIME_API void CalculateSimulationSpaceMotion(
	FSimSpaceMotionState&    MotionState,
	const ESimulationSpace   Space,
	const FTransform&        SimulationSpaceTransform,
	const float              Dt,
	const FSimSpaceSettings& Settings,
	FVector&                 SpaceLinearVel,
	FVector&                 SpaceAngularVel,
	FVector&                 SpaceLinearAcc,
	FVector&                 SpaceAngularAcc);

// Fills a body's transferred linear/angular velocity from the motion of its bone between two
// simulation-space transforms. The angular velocity is stored as a shortest-arc rotation vector
// (radians/sec) so its magnitude does not wrap when the per-frame rotation exceeds pi.
ANIMGRAPHRUNTIME_API void FillBodyVelocityFromPose(
	FBodyAnimData&    BodyData,
	const FTransform& PrevSimSpaceTM,
	const FTransform& NextSimSpaceTM,
	const float       DeltaSeconds);

//======================================================================================================================
// Other shared helpers.
//======================================================================================================================

// Computes the order in which bodies should be inserted into the simulation so that simulated
// bodies are sorted by LOD (highest-detail LOD first). Because each lower LOD's required bones are
// a subset of the higher LOD's, this lets the active body count change with LOD without any reordering.
ANIMGRAPHRUNTIME_API void ComputeBodyInsertionOrder(
	TArray<FBoneIndexType>&       InsertionOrder,
	const USkeletalMeshComponent& SKC);

// Resolves which physics asset a node should use: the override if set, otherwise (when
// bDefaultToSkeletalMeshPhysicsAsset is true) the anim instance's skeletal mesh physics asset.
ANIMGRAPHRUNTIME_API UPhysicsAsset* GetPhysicsAssetToBeUsed(
	const UAnimInstance* InAnimInstance,
	UPhysicsAsset*       OverridePhysicsAsset,
	bool                 bDefaultToSkeletalMeshPhysicsAsset);

// Combines a node's local LODThreshold property with its global LOD-threshold cvar value. When
// bUseLocalLODThresholdOnly is true (or the cvar is -1), the local threshold is used as-is;
// otherwise the smaller of the two is used (treating -1 as "no local limit"). Callers pass their
// own cvar value so each node keeps its own cvar.
ANIMGRAPHRUNTIME_API int32 GetLODThreshold(
	int32 LocalLODThreshold,
	int32 CVarLODThresholdValue,
	bool  bUseLocalLODThresholdOnly);

// Applies an impulse at a location to the body whose name matches BoneName (linear search over
// Bodies). Currently only used in-editor; will need optimizing if used in game.
ANIMGRAPHRUNTIME_API void AddImpulseAtLocation(
	TArrayView<ImmediatePhysics::FActorHandle*> Bodies,
	const FVector&                              Impulse,
	const FVector&                              Location,
	const FName                                 BoneName);

// Destroys all cloth-collider actors in the simulation and empties the array.
ANIMGRAPHRUNTIME_API void RemoveClothColliderObjects(
	ImmediatePhysics::FSimulation* Simulation,
	TArray<FClothCollider>&        ClothColliders);

// Updates the sim-space transform of each cloth collider actor from its driving bone.
// SpaceTransform is the simulation space. The kinematic target is set (rather than the world
// transform directly) to improve collision response (and also ensure the actor's bounding box is updated)
ANIMGRAPHRUNTIME_API void UpdateClothColliderObjects(
	TArrayView<FClothCollider> ClothColliders,
	const FTransform&          SpaceTransform);

// Marks world objects as expired when they haven't been seen for longer than ExpireTickCount, or
// when IsStillDesired returns false for them. IsStillDesired lets each node supply its own validity
// test (e.g. IsValid + valid body instance, or a richer "desired in sim" check).
ANIMGRAPHRUNTIME_API void ExpireWorldObjects(
	TMap<const UPrimitiveComponent*, FWorldObject>& ComponentsInSim,
	int32                                           ComponentsInSimTick,
	int32                                           ExpireTickCount,
	TFunctionRef<bool(const UPrimitiveComponent*)>  IsStillDesired);

// Destroys the actors of expired world objects and removes them from the map.
ANIMGRAPHRUNTIME_API void PurgeExpiredWorldObjects(
	ImmediatePhysics::FSimulation*                  Simulation,
	TMap<const UPrimitiveComponent*, FWorldObject>& ComponentsInSim);

// Applies pending radial forces, a uniform external force, and physics-field forces/torques to the
// simulated bodies (all converted into the given simulation space). The caller is responsible for
// any LLM/stat scopes. Does nothing when TotalMass <= 0.
ANIMGRAPHRUNTIME_API void UpdateWorldForces(
	TArrayView<ImmediatePhysics::FActorHandle*>                          Bodies,
	TArrayView<const USkeletalMeshComponent::FPendingRadialForces>       PendingRadialForces,
	FPerSolverFieldSystem&                                               PerSolverField,
	const ESimulationSpace                                               SimulationSpace,
	const FTransform&                                                    ComponentToWorld,
	const FTransform&                                                    BaseBoneTM,
	const FVector&                                                       ExternalForce,
	const double                                                         TotalMass,
	const double                                                         WorldTimeSeconds,
	const float                                                          DeltaSeconds);

// Initialises the sim transforms of any bodies that were introduced mid-simulation (e.g. after a LOD
// change) and haven't yet been initialised. Bodies with a parent body are placed relative to it from
// the incoming pose; root bodies are placed from the incoming component-space pose.
ANIMGRAPHRUNTIME_API void InitializeNewBodyTransformsDuringSimulation(
	TArrayView<const FOutputBoneData>           OutputBoneData,
	TArrayView<FBodyAnimData>                   BodyAnimData,
	TArrayView<ImmediatePhysics::FActorHandle*> Bodies,
	const ESimulationSpace                      SimulationSpace,
	FComponentSpacePoseContext&                 Output,
	const FTransform&                           ComponentTransform,
	const FTransform&                           BaseBoneTM);

} // namespace UE::Anim::RigidBody
