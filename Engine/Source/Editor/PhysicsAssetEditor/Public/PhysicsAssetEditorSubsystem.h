// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "BodySetupEnums.h"
#include "PhysicsEngine/ShapeElem.h"
#include "PhysicsEngine/ConstraintDrives.h"
#include "PhysicsAssetCreateBodyOptions.h"
#include "PhysicsAssetROMData.h"
#include "PhysicsAssetCapsuleFitData.h"

#include "PhysicsAssetEditorSubsystem.generated.h"

#define UE_API PHYSICSASSETEDITOR_API

class UPhysicsAsset;
class USkeletalMesh;
class USkeletalMeshComponent;
class UPhysicalMaterial;
class UAnimSequenceBase;
class IPhysicsAssetEditor;

/**
 * UPhysicsAssetEditorSubsystem
 *
 * Subsystem for exposing PhysicsAsset editing functionality to scripts (Python/Blueprint).
 *
 * All functions are asset-centric (take UPhysicsAsset* as first parameter).
 * Functions delegate to FPhysicsAssetUtils and direct UPhysicsAsset manipulation.
 *
 * Bodies, constraints and primitives are addressed by index. The indices are positional and
 * shift when something is deleted, so do not cache them across edits.
 * UPhysicsAssetToolset in the PhysicsToolsets plugin wraps this subsystem with a name-based
 * API for the subset of operations an agent needs, and that is the surface exposed over MCP.
 *
 * Note : UnrealEd only loads PhysicsAssetEditor on demand, so at editor startup this subsystem
 * does not exist yet and GetEditorSubsystem returns null until something opens a physics asset.
 * A script that runs before that has to load the module first, in Python that is
 * unreal.load_module('PhysicsAssetEditor').
 *
 * Every function wraps itself in its own transaction and calls PostEditChange, which costs
 * roughly 150ms on a character-sized asset. That is fine for a handful of edits but makes
 * rebuilding a whole asset property by property slow, so prefer CreateAllBodies where it fits.
 */
UCLASS(MinimalAPI)
class UPhysicsAssetEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UE_API UPhysicsAssetEditorSubsystem();

	// -----------------------------------------------------------------------
	// Active Editor Context
	// -----------------------------------------------------------------------

	/**
	 * Get the physics asset currently open in a PhAT editor.
	 * If multiple PhAT editors are open, returns the most recently activated one.
	 * @return The physics asset, or nullptr if no PhAT editor is open.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API UPhysicsAsset* GetActiveEditorPhysicsAsset() const;

	/**
	 * Get the skeletal mesh associated with a physics asset (its preview mesh).
	 * @return The skeletal mesh, or nullptr if none is set.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API USkeletalMesh* GetPhysicsAssetSkeletalMesh(const UPhysicsAsset* PhysicsAsset) const;

	// -----------------------------------------------------------------------
	// A. Query & Inspection (read-only)
	// -----------------------------------------------------------------------

	/** Get the number of bodies in the physics asset. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetBodyCount(const UPhysicsAsset* PhysicsAsset) const;

	/** Get all body (bone) names in the physics asset. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<FName> GetAllBodyNames(const UPhysicsAsset* PhysicsAsset) const;

	/** Find the body index for a given bone name. Returns INDEX_NONE (-1) if not found. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 FindBodyIndex(const UPhysicsAsset* PhysicsAsset, FName BoneName) const;

	/** Get the bone name associated with a body index. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FName GetBodyBoneName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Get the physics type (Default, Kinematic, Simulated) of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TEnumAsByte<EPhysicsType> GetBodyPhysicsType(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Get the number of constraints in the physics asset. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetConstraintCount(const UPhysicsAsset* PhysicsAsset) const;

	/** Find a constraint index by constraint name. Returns INDEX_NONE (-1) if not found. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 FindConstraintIndex(const UPhysicsAsset* PhysicsAsset, FName ConstraintName) const;

	/** Find a constraint index by the two bone names it connects. Returns INDEX_NONE (-1) if not found. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 FindConstraintByBoneNames(const UPhysicsAsset* PhysicsAsset, FName Bone1Name, FName Bone2Name) const;

	/** Get the bone names connected by a constraint at the specified index. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintBoneNames(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FName& OutBone1Name, FName& OutBone2Name) const;

	/** Check whether collision is enabled between two bodies. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsCollisionEnabledBetween(const UPhysicsAsset* PhysicsAsset, int32 BodyIndexA, int32 BodyIndexB) const;

	/** Get the number of collision primitives of a given shape type on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetPrimitiveCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType) const;

	/** Get body indices below (and optionally including) the specified bone in the skeleton hierarchy. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<int32> GetBodyIndicesBelow(const UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, FName BoneName, bool bIncludeParent = true) const;

	/**
	 * Find the parent body index for a given body. Walks up the skeleton hierarchy until a bone with a physics body is found.
	 * @return The parent body index, or INDEX_NONE (-1) if no parent body exists.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 FindParentBodyIndex(const UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, int32 BodyIndex) const;

	// -----------------------------------------------------------------------
	// A2. Skeleton Query (operates on USkeletalMesh, not UPhysicsAsset)
	// -----------------------------------------------------------------------

	/** Get the number of bones in the skeletal mesh's reference skeleton. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetSkeletonBoneCount(const USkeletalMesh* SkelMesh) const;

	/** Get the bone name at the given index in the skeletal mesh's reference skeleton. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FName GetSkeletonBoneName(const USkeletalMesh* SkelMesh, int32 BoneIndex) const;

	/** Find the bone index for a given bone name in the skeletal mesh's reference skeleton. Returns INDEX_NONE (-1) if not found. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 FindSkeletonBoneIndex(const USkeletalMesh* SkelMesh, FName BoneName) const;

	/** Get the parent bone index for the given bone. Returns INDEX_NONE (-1) for root bones. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetSkeletonBoneParentIndex(const USkeletalMesh* SkelMesh, int32 BoneIndex) const;

	/** Get the bone's reference pose translation relative to its parent (bone-local offset). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetSkeletonBoneLocalTranslation(const USkeletalMesh* SkelMesh, int32 BoneIndex) const;

	/** Get the bone's reference pose rotation relative to its parent (bone-local rotation). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FRotator GetSkeletonBoneLocalRotation(const USkeletalMesh* SkelMesh, int32 BoneIndex) const;

	/** Get the bone's transform in component space (composed from root down to this bone). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FTransform GetSkeletonBoneComponentSpaceTransform(const USkeletalMesh* SkelMesh, int32 BoneIndex) const;

	// -----------------------------------------------------------------------
	// A3. Mesh Vertex Data
	// -----------------------------------------------------------------------

	/**
	 * Get the vertices associated with a bone, in bone-local space.
	 * @param SkelMesh		The skeletal mesh to query.
	 * @param BoneName		The bone to get vertices for.
	 * @param bDominantOnly	If true, only return vertices where this bone is the dominant influence.
	 * @param LodIndex		Which LOD to sample vertices from.
	 * @return Array of vertex positions in bone-local space. Empty if bone has no vertices.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<FVector> GetBoneVertices(const USkeletalMesh* SkelMesh, FName BoneName, bool bDominantOnly = true, int32 LodIndex = 0) const;

	/**
	 * Get vertices that have skinning weights to ANY of the specified bones, in component space.
	 * This is useful for accumulated bones (short bone chains) and absorb bones (hand/foot with descendants).
	 *
	 * @param SkelMesh			The skeletal mesh to query.
	 * @param BoneNames			Array of bone names to include vertices for.
	 * @param MinWeight			Minimum skinning weight threshold (0.0-1.0). Only include vertices with weight >= this value to ANY of the bones.
	 * @param LodIndex			Which LOD to sample vertices from.
	 * @return Array of vertex positions in component space that have non-zero weights to any of the specified bones.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<FVector> GetBoneVerticesWeighted(const USkeletalMesh* SkelMesh, const TArray<FName>& BoneNames, float MinWeight = 0.01f, int32 LodIndex = 0) const;

	// -----------------------------------------------------------------------
	// A4. Capsule Fitting
	// -----------------------------------------------------------------------

	/**
	 * Compute a fitted capsule for a bone using the axis defined by BoneIndex -> ChildBoneIndex.
	 * Gathers bone-local vertices from the render mesh, computes perpendicular distances to the
	 * bone axis, and returns the radius at the specified percentile for outlier trimming.
	 *
	 * @param SkelMesh			The skeletal mesh to sample vertices from.
	 * @param BoneIndex			The bone whose vertices define the capsule cross-section.
	 * @param ChildBoneIndex	The child bone whose local translation defines the capsule axis direction and length.
	 * @param InlierPercentile	Fraction of vertices to cover (0.0-1.0). 1.0 = max radius. 0.95 = 95th percentile.
	 * @param bDominantOnly		If true, only use vertices where BoneIndex is the dominant influence.
	 * @param LodIndex			Which LOD to sample vertices from.
	 * @return Capsule fit result including radius, length, center, and rotation. bIsValid is false on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FPhysicsAssetCapsuleFitResult ComputeFittedCapsule(
		const USkeletalMesh* SkelMesh,
		int32 BoneIndex,
		int32 ChildBoneIndex,
		float InlierPercentile = 1.0f,
		bool bDominantOnly = true,
		int32 LodIndex = 0) const;

	/**
	 * Compute a fitted capsule using PCA to determine the capsule axis from vertex distribution.
	 * Use this for bones without a single obvious child (branching bones, terminal bones like hands).
	 * The dominant eigenvector of the vertex covariance matrix defines the capsule axis.
	 *
	 * @param SkelMesh			The skeletal mesh to sample vertices from.
	 * @param BoneIndex			The bone whose vertices define the capsule.
	 * @param InlierPercentile	Fraction of vertices to cover (0.0-1.0). 1.0 = max radius. 0.95 = 95th percentile.
	 * @param bDominantOnly		If true, only use vertices where BoneIndex is the dominant influence.
	 * @param LodIndex			Which LOD to sample vertices from.
	 * @return Capsule fit result including radius, length, center, and rotation. bIsValid is false on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FPhysicsAssetCapsuleFitResult ComputeFittedCapsulePCA(
		const USkeletalMesh* SkelMesh,
		int32 BoneIndex,
		float InlierPercentile = 1.0f,
		bool bDominantOnly = true,
		int32 LodIndex = 0) const;

	// -----------------------------------------------------------------------
	// B. Body Management
	// -----------------------------------------------------------------------

	/**
	 * Create a new UPhysicsAsset at the specified asset path, associated with the given skeletal mesh.
	 * @param AssetPath		The content path for the new asset (e.g. "/Game/MyFolder/MyPhysicsAsset").
	 * @param SkelMesh		The skeletal mesh to associate as the preview mesh.
	 * @return The newly created physics asset, or nullptr on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API UPhysicsAsset* CreatePhysicsAsset(const FString& AssetPath, USkeletalMesh* SkelMesh);

	/**
	 * Create an empty body (no collision geometry) for a bone in the physics asset.
	 * Use this when you want to add custom primitives manually afterwards.
	 * @param PhysicsAsset		The physics asset to modify.
	 * @param BoneName			The bone to create a body for.
	 * @return The index of the newly created body, or INDEX_NONE (-1) on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 CreateEmptyBody(UPhysicsAsset* PhysicsAsset, FName BoneName);

	/**
	 * Create a new body for a specific bone in the physics asset.
	 * @param PhysicsAsset		The physics asset to modify.
	 * @param SkelMesh			The skeletal mesh used to generate collision geometry.
	 * @param BoneName			The bone to create a body for.
	 * @param Options			Body creation options.
	 * @return The index of the newly created body, or INDEX_NONE (-1) on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 CreateBody(UPhysicsAsset* PhysicsAsset, USkeletalMesh* SkelMesh, FName BoneName, const FPhysicsAssetCreateBodyOptions& Options);

	/**
	 * Recreate the entire physics asset from a skeletal mesh.
	 * @param PhysicsAsset		The physics asset to regenerate.
	 * @param SkelMesh			The skeletal mesh source.
	 * @param Options			Body creation options.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool CreateAllBodies(UPhysicsAsset* PhysicsAsset, USkeletalMesh* SkelMesh, const FPhysicsAssetCreateBodyOptions& Options);

	/**
	 * Delete a body at the specified index.
	 * @return true if the body was successfully deleted.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool DeleteBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex);

	/** Set the physics type (Default, Kinematic, Simulated) of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyPhysicsType(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EPhysicsType> PhysicsType);

	/**
	 * Rotate all primitives in a body by a delta rotation.
	 * Applies to primitive centers and orientations (spheres, boxes, capsules, tapered capsules).
	 * Convex hulls are rotated vertex-by-vertex.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void RotateBodyPrimitives(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FRotator DeltaRotation);

	/**
	 * Set the physics type for all bodies below (and including) the specified bone.
	 * @return The number of bodies modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SetAllBodiesBelowPhysicsType(UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, FName BoneName, TEnumAsByte<EPhysicsType> PhysicsType);

	/** Get the mass override value of a body (MassInKgOverride). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyMassOverride(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/**
	 * Set the mass override of a body. Also enables bOverrideMass.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetBodyMassOverride(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MassInKg);

	// -----------------------------------------------------------------------
	// B2. Body Physics Properties
	// -----------------------------------------------------------------------

	// --- Damping ---

	/** Get the linear damping of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyLinearDamping(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the linear damping of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyLinearDamping(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float LinearDamping);

	/** Get the angular damping of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyAngularDamping(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the angular damping of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyAngularDamping(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float AngularDamping);

	// --- Center of Mass ---

	/** Get the center of mass offset (COMNudge) of a body in bone space. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetBodyCenterOfMassOffset(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the center of mass offset (COMNudge) of a body in bone space. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyCenterOfMassOffset(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector COMOffset);

	// --- Mass ---

	/** Get the mass scale of a body (per-instance multiplier applied on top of computed or overridden mass). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyMassScale(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the mass scale of a body (per-instance multiplier applied on top of computed or overridden mass). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyMassScale(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MassScale);

	/** Check whether the mass override is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyMassOverrideEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	// --- Inertia ---

	/** Get the inertia tensor scale of a body (per-axis multiplier on the computed inertia tensor). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetBodyInertiaTensorScale(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the inertia tensor scale of a body (per-axis multiplier on the computed inertia tensor). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyInertiaTensorScale(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector InertiaTensorScale);

	/** Get whether inertia conditioning is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyInertiaConditioningEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether inertia conditioning is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyInertiaConditioningEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnabled);

	// --- Velocity ---

	/**
	 * Get the max angular velocity of a body (degrees/sec).
	 * Returns the custom override value if set, otherwise the engine default.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyMaxAngularVelocity(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/**
	 * Set the max angular velocity of a body (degrees/sec). Also enables bOverrideMaxAngularVelocity.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyMaxAngularVelocity(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MaxAngularVelocity);

	/**
	 * Get the max depenetration velocity of a body.
	 * Returns 0 if the override is not enabled.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyMaxDepenetrationVelocity(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/**
	 * Set the max depenetration velocity of a body. Also enables bOverrideMaxDepenetrationVelocity.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyMaxDepenetrationVelocity(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MaxDepenetrationVelocity);

	/** Check whether the max angular velocity override is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyMaxAngularVelocityOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Enable or disable the max angular velocity override on a body (without changing the value). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyMaxAngularVelocityOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverride);

	/** Check whether the max depenetration velocity override is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyMaxDepenetrationVelocityOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Enable or disable the max depenetration velocity override on a body (without changing the value). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyMaxDepenetrationVelocityOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverride);

	// --- Simulation Flags ---

	/** Get whether a body has physics simulation enabled. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodySimulatePhysics(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether a body has physics simulation enabled. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodySimulatePhysics(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bSimulatePhysics);

	/** Get whether gravity is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyGravityEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether gravity is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyGravityEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnableGravity);

	/** Get whether continuous collision detection (CCD) is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyCCDEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether continuous collision detection (CCD) is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyCCDEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bUseCCD);

	// --- Collision Notification ---

	/** Get whether hit events fire when this body collides during physics simulation. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyNotifyRigidBodyCollisionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether hit events fire when this body collides during physics simulation. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyNotifyRigidBodyCollisionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bNotifyCollision);

	/** Get whether analytic collisions are ignored (treating objects as general implicit surfaces). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyIgnoreAnalyticCollisionsEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether analytic collisions are ignored (treating objects as general implicit surfaces). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyIgnoreAnalyticCollisionsEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bIgnoreAnalyticCollisions);

	/** Get whether smooth edge collisions are enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodySmoothEdgeCollisionsEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether smooth edge collisions are enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodySmoothEdgeCollisionsEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bSmoothEdgeCollisions);

	/** Get whether contact modification is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyContactModificationEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether contact modification is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyContactModificationEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bContactModification);

	// --- Axis Locking ---

	/** Get whether translation is locked on the body */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether translation is locked on the body */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockTranslation);

	/** Get whether rotation is locked on the body */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether rotation is locked on the body */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockRotation);

	/** Get whether X-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyXTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether X-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyXTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockXTranslation);

	/** Get whether Y-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyYTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether Y-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyYTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockYTranslation);

	/** Get whether Z-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyZTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether Z-axis translation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyZTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockZTranslation);

	/** Get whether X-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyXRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether X-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyXRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockXRotation);

	/** Get whether Y-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyYRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether Y-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyYRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockYRotation);

	/** Get whether Z-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyZRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether Z-axis rotation is locked on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyZRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockZRotation);

	// --- Advanced ---

	/** Get whether one-way interaction is enabled (bodies without the flag are treated as having infinite mass). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyOneWayInteractionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether one-way interaction is enabled (bodies without the flag are treated as having infinite mass). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyOneWayInteractionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOneWayInteraction);

	/** Get whether the walkable slope override is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyWalkableSlopeOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether the walkable slope override is enabled on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyWalkableSlopeOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverrideWalkableSlope);

	/** Get whether partial island sleeping is allowed for the body's island (experimental). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyPartialIslandSleepAllowed(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether partial island sleeping is allowed for the body's island (experimental). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyPartialIslandSleepAllowed(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bAllowPartialIslandSleep);

	// --- Sleep ---

	/** Get whether a body starts awake. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsBodyStartAwake(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set whether a body starts awake. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyStartAwake(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bStartAwake);

	/** Get the custom sleep threshold multiplier of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyCustomSleepThresholdMultiplier(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the custom sleep threshold multiplier of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyCustomSleepThresholdMultiplier(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float Multiplier);

	/** Get the stabilization threshold multiplier of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetBodyStabilizationThresholdMultiplier(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the stabilization threshold multiplier of a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyStabilizationThresholdMultiplier(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float Multiplier);

	// --- Solver ---

	/** Get the position solver iteration count override for a body. Returns 0 if not overridden. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetBodyPositionSolverIterationCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Get the velocity solver iteration count override for a body. Returns 0 if not overridden. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetBodyVelocitySolverIterationCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/**
	 * Set the solver iteration counts for a body. Also enables bOverrideIterationCounts.
	 * @param PositionIterations	Position solver iterations (0 = engine default).
	 * @param VelocityIterations	Velocity solver iterations (0 = engine default).
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodySolverIterationCounts(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 PositionIterations, int32 VelocityIterations);

	// -----------------------------------------------------------------------
	// C. Primitive / Shape Management
	// -----------------------------------------------------------------------

	/**
	 * Add a sphere primitive to a body.
	 * @return The index of the new sphere element, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 AddSphereToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, float Radius);

	/**
	 * Add a box primitive to a body.
	 * @return The index of the new box element, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 AddBoxToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, FVector Extents);

	/**
	 * Add a capsule primitive to a body.
	 * @return The index of the new capsule element, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 AddCapsuleToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, float Radius, float Length);

	/**
	 * Get the properties of a capsule (sphyl) primitive on a body.
	 * @return true if the capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetCapsuleProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex,
		FVector& OutCenter, FRotator& OutRotation, float& OutRadius, float& OutLength) const;

	/**
	 * Get the properties of a sphere primitive on a body.
	 * @return true if the sphere was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetSphereProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex,
		FVector& OutCenter, float& OutRadius) const;

	/**
	 * Set the radius of a sphere primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetSphereRadius(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, float NewRadius);

	/**
	 * Set the center of a sphere primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetSphereCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, FVector BoneSpacePosition);

	/**
	 * Get the center of a sphere primitive on a body.
	 * @return true if the sphere was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetSphereCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, FVector& OutCenter) const;

	/**
	 * Get the properties of a box primitive on a body.
	 * @return true if the box was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetBoxProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex,
		FVector& OutCenter, FRotator& OutRotation, float& OutX, float& OutY, float& OutZ) const;

	/**
	 * Set the extents (X, Y, Z half-dimensions) of a box primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetBoxExtents(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, float X, float Y, float Z);

	/**
	 * Set the center of a box primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetBoxCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FVector BoneSpacePosition);

	/**
	 * Set the rotation of a box primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetBoxRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FRotator BoneSpaceOrientation);

	/**
	 * Get the center of a box primitive on a body.
	 * @return true if the box was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetBoxCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FVector& OutCenter) const;

	/**
	 * Get the rotation of a box primitive on a body.
	 * @return true if the box was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetBoxRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FRotator& OutRotation) const;

	/**
	 * Set the radius of a capsule (sphyl) primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetCapsuleRadius(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, float NewRadius);

	/**
	 * Set the center of a capsule (sphyl) primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetCapsuleCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FVector BoneSpacePosition);

	/**
	 * Set the rotation of a capsule (sphyl) primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetCapsuleRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FRotator BoneSpaceOrientation);

	/**
	 * Get the center of a capsule (sphyl) primitive on a body.
	 * @return true if the capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetCapsuleCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FVector& OutCenter) const;

	/**
	 * Get the rotation of a capsule (sphyl) primitive on a body.
	 * @return true if the capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetCapsuleRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FRotator& OutRotation) const;

	/**
	 * Set the length of a capsule (sphyl) primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetCapsuleLength(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, float NewLength);

	/**
	 * Delete a specific primitive from a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool DeletePrimitive(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex);

	/**
	 * Add a tapered capsule primitive to a body.
	 * @return The index of the new tapered capsule element, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 AddTaperedCapsuleToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, float Radius0, float Radius1, float Length);

	/**
	 * Get the properties of a tapered capsule primitive on a body.
	 * @return true if the tapered capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetTaperedCapsuleProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex,
		FVector& OutCenter, FRotator& OutRotation, float& OutRadius0, float& OutRadius1, float& OutLength) const;

	/**
	 * Get the center of a tapered capsule primitive on a body.
	 * @return true if the tapered capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetTaperedCapsuleCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FVector& OutCenter) const;

	/**
	 * Set the center of a tapered capsule primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetTaperedCapsuleCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FVector BoneSpacePosition);

	/**
	 * Get the rotation of a tapered capsule primitive on a body.
	 * @return true if the tapered capsule was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetTaperedCapsuleRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FRotator& OutRotation) const;

	/**
	 * Set the rotation of a tapered capsule primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetTaperedCapsuleRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FRotator BoneSpaceOrientation);

	/**
	 * Add a convex hull primitive to a body.
	 * @return The index of the new convex element, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 AddConvexToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, const TArray<FVector>& Vertices, FTransform Transform);

	/**
	 * Get the properties of a convex hull primitive on a body.
	 * @return true if the convex element was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetConvexProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex,
		TArray<FVector>& OutVertices, FTransform& OutTransform) const;

	/**
	 * Get the transform of a convex hull primitive on a body.
	 * @return true if the convex element was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetConvexTransform(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex, FTransform& OutTransform) const;

	/**
	 * Set the transform of a convex hull primitive on a body.
	 * @return true on success.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetConvexTransform(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex, const FTransform& Transform);

	/**
	 * Copy all primitives of a given shape type from one body to another (potentially across physics assets).
	 * Primitives are copied as-is without geometric adjustment. Useful for opaque shape types
	 * (LevelSet, SkinnedLevelSet, MLLevelSet, SkinnedTriangleMesh) where individual property access is not available.
	 * @return The number of primitives copied, or -1 on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 CopyPrimitivesToBody(UPhysicsAsset* SourcePhysicsAsset, int32 SourceBodyIndex,
		UPhysicsAsset* TargetPhysicsAsset, int32 TargetBodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType);

	/** Get the collision enabled state of a specific primitive. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TEnumAsByte<ECollisionEnabled::Type> GetPrimitiveCollisionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const;

	/** Set the collision enabled state of a specific primitive. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetPrimitiveCollisionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, TEnumAsByte<ECollisionEnabled::Type> CollisionEnabled);

	/** Set whether a specific primitive contributes to the body's mass. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetPrimitiveContributeToMass(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, bool bContributeToMass);

	/** Get whether a specific primitive contributes to the body's mass. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool GetPrimitiveContributeToMass(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const;

	/** Get the bone-space transform (position + orientation) of a specific primitive. Works for all shape types. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FTransform GetPrimitiveTransform(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const;

	/** Set the bone-space transform (position + orientation) of a specific primitive. Works for all shape types. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool SetPrimitiveTransform(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, const FTransform& Transform);

	/** Get the user-defined name of a specific primitive. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FName GetPrimitiveName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const;

	/** Set the user-defined name of a specific primitive. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetPrimitiveName(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, FName Name);

	/** Get the rest offset of a specific primitive (contact smoothing radius). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API float GetPrimitiveRestOffset(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const;

	/** Set the rest offset of a specific primitive. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetPrimitiveRestOffset(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, float RestOffset);

	// -----------------------------------------------------------------------
	// D. Constraint Management
	// -----------------------------------------------------------------------

	/**
	 * Create a new constraint between two bones.
	 * Always adds a constraint, so a child bone can be constrained more than once.
	 * @return The index of the new constraint, or INDEX_NONE on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 CreateConstraint(UPhysicsAsset* PhysicsAsset, FName Bone1Name, FName Bone2Name);

	/**
	 * Delete a constraint at the specified index.
	 * @return true if the constraint was deleted.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool DeleteConstraint(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex);

	/** Set the angular limits (in degrees) for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularLimits(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, float Swing1LimitDeg, float Swing2LimitDeg, float TwistLimitDeg);

	/** Get the angular limits (in degrees) for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintAngularLimits(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, float& OutSwing1LimitDeg, float& OutSwing2LimitDeg, float& OutTwistLimitDeg) const;

	/** Set the angular motion types for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularMotion(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularConstraintMotion> Swing1Motion, TEnumAsByte<EAngularConstraintMotion> Swing2Motion, TEnumAsByte<EAngularConstraintMotion> TwistMotion);

	/** Get the angular motion types for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintAngularMotion(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularConstraintMotion>& OutSwing1Motion, TEnumAsByte<EAngularConstraintMotion>& OutSwing2Motion, TEnumAsByte<EAngularConstraintMotion>& OutTwistMotion) const;

	/** Set the linear limits for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearLimits(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<ELinearConstraintMotion> XMotion, TEnumAsByte<ELinearConstraintMotion> YMotion, TEnumAsByte<ELinearConstraintMotion> ZMotion, float Limit);

	/** Get the linear limits for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintLinearLimits(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<ELinearConstraintMotion>& OutXMotion, TEnumAsByte<ELinearConstraintMotion>& OutYMotion, TEnumAsByte<ELinearConstraintMotion>& OutZMotion, float& OutLimit) const;

	/** Apply a named constraint profile. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintProfile(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FName ProfileName);

	// -----------------------------------------------------------------------
	// D2. Constraint Frame & Animation ROM
	// -----------------------------------------------------------------------

	/** Get the reference frame transform for a constraint (Frame1 = child, Frame2 = parent). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FTransform GetConstraintRefFrame(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, EConstraintFrame::Type Frame) const;

	/** Set the reference frame transform for a constraint (Frame1 = child, Frame2 = parent). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintRefFrame(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, EConstraintFrame::Type Frame, const FTransform& RefFrame);

	/** Get the AngularRotationOffset of a constraint (biases limit center). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FRotator GetConstraintAngularRotationOffset(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the AngularRotationOffset of a constraint (biases limit center). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularRotationOffset(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FRotator Offset);

	/**
	 * Compute the range of motion a constraint experiences during an animation.
	 * Samples the animation at NumSamples evenly-spaced times (0 = one per frame) and
	 * decomposes each pose into swing1/swing2/twist angles relative to the constraint frames
	 * and AngularRotationOffset.
	 *
	 * @param PhysicsAsset		The physics asset containing the constraint.
	 * @param ConstraintIndex	Index of the constraint to analyse.
	 * @param AnimSequence		The animation to sample.
	 * @param NumSamples		Number of samples (0 = one per frame).
	 * @param OutSamples		Per-sample swing/twist decomposition.
	 * @return Aggregate min/max bounds across all samples.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FPhysicsAssetConstraintROMBounds ComputeAnimationROM(
		const UPhysicsAsset* PhysicsAsset,
		int32 ConstraintIndex,
		const UAnimSequenceBase* AnimSequence,
		int32 NumSamples,
		TArray<FPhysicsAssetConstraintROMSample>& OutSamples) const;

	/**
	 * Compute ROM bounds using candidate constraint frame orientations instead of reading
	 * frames from the constraint. Used by the optimiser's grid search to evaluate candidate
	 * orientations without modifying the asset.
	 *
	 * @param PhysicsAsset		The physics asset containing the constraint.
	 * @param ConstraintIndex	Index of the constraint (bone names are read from it).
	 * @param AnimSequence		The animation to sample.
	 * @param NumSamples		Number of samples (0 = one per frame).
	 * @param CandidateFrame1	Candidate child constraint frame.
	 * @param CandidateFrame2	Candidate parent constraint frame.
	 * @return Aggregate min/max bounds across all samples.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FPhysicsAssetConstraintROMBounds ComputeAnimationROMForOrientation(
		const UPhysicsAsset* PhysicsAsset,
		int32 ConstraintIndex,
		const UAnimSequenceBase* AnimSequence,
		int32 NumSamples,
		const FTransform& CandidateFrame1,
		const FTransform& CandidateFrame2) const;

	// -----------------------------------------------------------------------
	// D3. Constraint Drive & Misc Properties
	// -----------------------------------------------------------------------

	/** Get the angular drive mode for a constraint (SLERP or Twist And Swing). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TEnumAsByte<EAngularDriveMode::Type> GetConstraintAngularDriveMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the angular drive mode for a constraint. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularDriveMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularDriveMode::Type> DriveMode);

	/**
	 * Get the angular drive parameters for a specific axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintAngularDriveParams(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType,
		float& OutSpring, float& OutDamping, float& OutMaxForce) const;

	/**
	 * Set the angular drive parameters for a specific axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularDriveParams(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType,
		float Spring, float Damping, float MaxForce);

	/**
	 * Get the linear drive parameters for a specific axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void GetConstraintLinearDriveParams(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis,
		float& OutSpring, float& OutDamping, float& OutMaxForce) const;

	/**
	 * Set the linear drive parameters for a specific axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearDriveParams(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis,
		float Spring, float Damping, float MaxForce);

	// --- Linear Motor Enable / Target ---

	/**
	 * Check whether the position drive is enabled on a linear drive axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintLinearPositionDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis) const;

	/**
	 * Enable or disable the position drive on a linear drive axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearPositionDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis, bool bEnabled);

	/**
	 * Check whether the velocity drive is enabled on a linear drive axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintLinearVelocityDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis) const;

	/**
	 * Enable or disable the velocity drive on a linear drive axis.
	 * @param Axis  0=X, 1=Y, 2=Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearVelocityDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis, bool bEnabled);

	/** Get the linear drive position target. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetConstraintLinearPositionTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the linear drive position target. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearPositionTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector PositionTarget);

	/** Get the linear drive velocity target. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetConstraintLinearVelocityTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the linear drive velocity target. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearVelocityTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector VelocityTarget);

	/** Check whether the linear drive uses acceleration mode (true) or force mode (false). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintLinearDriveAccelerationMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set whether the linear drive uses acceleration mode (true) or force mode (false). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintLinearDriveAccelerationMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bAccelerationMode);

	// --- Angular Motor Enable / Target ---

	/**
	 * Check whether the orientation (position) drive is enabled on an angular drive axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintAngularOrientationDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType) const;

	/**
	 * Enable or disable the orientation (position) drive on an angular drive axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularOrientationDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType, bool bEnabled);

	/**
	 * Check whether the angular velocity drive is enabled on an angular drive axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintAngularVelocityDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType) const;

	/**
	 * Enable or disable the angular velocity drive on an angular drive axis.
	 * @param AxisType  0=Swing, 1=Twist, 2=SLERP.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularVelocityDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType, bool bEnabled);

	/** Get the angular drive orientation target (relative to the body reference frame). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FRotator GetConstraintAngularOrientationTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the angular drive orientation target (relative to the body reference frame). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularOrientationTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FRotator OrientationTarget);

	/** Get the angular drive velocity target (revolutions per second, relative to the body reference frame). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FVector GetConstraintAngularVelocityTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set the angular drive velocity target (revolutions per second, relative to the body reference frame). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularVelocityTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector VelocityTarget);

	/** Check whether the angular drive uses acceleration mode (true) or force mode (false). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintAngularDriveAccelerationMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set whether the angular drive uses acceleration mode (true) or force mode (false). */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintAngularDriveAccelerationMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bAccelerationMode);

	/** Get whether collision is disabled between the constrained bodies. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintCollisionDisabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set whether collision is disabled between the constrained bodies. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintCollisionDisabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bDisableCollision);

	/** Get whether the parent body dominates during mass conditioning. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool IsConstraintParentDominates(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	/** Set whether the parent body dominates during mass conditioning. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetConstraintParentDominates(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bParentDominates);

	/**
	 * Get the list of named constraint profiles available on a constraint template.
	 * Does not indicate which profile is currently active (profiles are applied by copying properties).
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<FName> GetConstraintProfileNames(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const;

	// -----------------------------------------------------------------------
	// E. Collision Pair Management
	// -----------------------------------------------------------------------

	/** Enable or disable collision between two bodies. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetCollisionBetween(UPhysicsAsset* PhysicsAsset, int32 BodyIndexA, int32 BodyIndexB, bool bEnableCollision);

	/**
	 * Enable or disable collision between the specified body and all other bodies.
	 * @return The number of body pairs modified.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 EnableCollisionAll(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnableCollision);

	/**
	 * Get all disabled collision pairs in the physics asset.
	 * Each pair is returned as two body indices. Order within a pair is not significant.
	 * @param OutBodyIndexA   Array of first body indices (parallel with OutBodyIndexB).
	 * @param OutBodyIndexB   Array of second body indices (parallel with OutBodyIndexA).
	 * @return The number of disabled pairs.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 GetAllDisabledCollisionPairs(const UPhysicsAsset* PhysicsAsset, TArray<int32>& OutBodyIndexA, TArray<int32>& OutBodyIndexB) const;

	// -----------------------------------------------------------------------
	// F. Weld & Physical Material
	// -----------------------------------------------------------------------

	/**
	 * Weld two bodies together, merging collision from AddBodyIndex into BaseBodyIndex.
	 * @param SkelMeshComp	Optional skeletal mesh component for transform context.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void WeldBodies(UPhysicsAsset* PhysicsAsset, int32 BaseBodyIndex, int32 AddBodyIndex, USkeletalMeshComponent* SkelMeshComp);

	/** Set the physical material on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyPhysicalMaterial(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, UPhysicalMaterial* PhysicalMaterial);

	/** Get the physical material assigned to a body. Returns nullptr if none set. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API UPhysicalMaterial* GetBodyPhysicalMaterial(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Get the collision profile name assigned to a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API FName GetBodyCollisionProfileName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const;

	/** Set the collision profile name on a body. */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API void SetBodyCollisionProfileName(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FName ProfileName);

	// -----------------------------------------------------------------------
	// G. Editor Selection (requires an active PhAT editor for the asset)
	// All Select* functions are additive. Use ClearSelection() first for replace semantics.
	// -----------------------------------------------------------------------

	// --- Body Selection ---

	/**
	 * Additively select bodies whose bone name matches any of the wildcard patterns.
	 * @param Patterns	Array of wildcard patterns (e.g. "*thigh*", "calf_?"). OR logic across patterns.
	 * @return The number of bodies matched and added to the selection, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectBodiesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	/**
	 * Deselect bodies whose bone name matches any of the wildcard patterns.
	 * @return The number of bodies matched and removed from the selection, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 DeselectBodiesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	/**
	 * Additively select bodies that contain at least one primitive of the given shape type.
	 * @return The number of bodies matched and added to the selection, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectBodiesByPrimitiveType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EAggCollisionShape::Type> ShapeType);

	/**
	 * Additively select bodies whose physics type matches the given type.
	 * @return The number of bodies matched and added to the selection, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectBodiesByPhysicsType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EPhysicsType> PhysicsType);

	/**
	 * Additively select bodies by index in the active PhAT editor.
	 * @return The number of bodies selected, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectBodiesByIndex(UPhysicsAsset* PhysicsAsset, const TArray<int32>& BodyIndices);

	/**
	 * Get the body indices currently selected in the active PhAT editor.
	 * @return The selected body indices, or empty array if no editor is open.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<int32> GetSelectedBodyIndices(UPhysicsAsset* PhysicsAsset);

	// --- Bone Selection ---

	/**
	 * Additively select skeleton bones whose name matches any of the wildcard patterns.
	 * @param SkelMesh	The skeletal mesh providing the skeleton for bone name lookup.
	 * @param Patterns	Array of wildcard patterns. OR logic across patterns.
	 * @return The number of bones matched, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectBonesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, const TArray<FString>& Patterns);

	// --- Primitive Selection ---

	/**
	 * Additively select primitives of the given shape type across all bodies.
	 * @return The number of bodies containing matching primitives, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectPrimitivesByType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EAggCollisionShape::Type> ShapeType);

	/**
	 * Additively select all primitives on bodies whose bone name matches any of the wildcard patterns.
	 * @return The number of bodies matched, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectPrimitivesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	// --- Center of Mass Selection ---

	/**
	 * Additively select center-of-mass markers for bodies whose bone name matches any of the wildcard patterns.
	 * @return The number of bodies matched, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectCenterOfMassByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	// --- Constraint Selection ---

	/**
	 * Additively select constraints whose parent bone (Bone2) name matches any of the wildcard patterns.
	 * @return The number of constraints matched, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectConstraintsByParentBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	/**
	 * Additively select constraints whose child bone (Bone1) name matches any of the wildcard patterns.
	 * @return The number of constraints matched, or -1 if no active PhAT editor was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API int32 SelectConstraintsByChildBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns);

	/**
	 * Get the constraint indices currently selected in the active PhAT editor.
	 * @return The selected constraint indices, or empty array if no editor is open.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API TArray<int32> GetSelectedConstraintIndices(UPhysicsAsset* PhysicsAsset);

	// --- Clear ---

	/**
	 * Clear all selection in the active PhAT editor (bodies, constraints, primitives, center of mass, bones).
	 * @return true if the editor was found and selection cleared, false otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Physics Asset")
	UE_API bool ClearSelection(UPhysicsAsset* PhysicsAsset);

private:
	/** Find the active IPhysicsAssetEditor for the given asset. Logs error on failure. */
	IPhysicsAssetEditor* FindPhysicsAssetEditorForAsset(UPhysicsAsset* PhysicsAsset, const TCHAR* FunctionName) const;

	/** Return true if Name matches any of the wildcard patterns (case-insensitive). */
	static bool MatchesAnyPattern(const FString& Name, const TArray<FString>& Patterns);

	/** Internal validation that checks editor state and null asset. Returns false and logs if invalid. */
	bool ValidatePhysicsAsset(const UPhysicsAsset* PhysicsAsset, const TCHAR* FunctionName) const;

	/** Internal validation that also checks body index bounds. */
	bool ValidateBodyIndex(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, const TCHAR* FunctionName) const;

	/** Access a shape element by type and index. Returns nullptr and logs on failure. */
	FKShapeElem* GetShapeElement(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex,
		EAggCollisionShape::Type ShapeType, int32 PrimitiveIndex, const TCHAR* FunctionName) const;

	/** Internal validation that checks constraint index bounds. */
	bool ValidateConstraintIndex(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, const TCHAR* FunctionName) const;
};

#undef UE_API
