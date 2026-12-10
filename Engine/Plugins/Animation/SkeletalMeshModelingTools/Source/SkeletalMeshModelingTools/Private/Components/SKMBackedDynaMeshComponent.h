// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/DynamicMeshComponent.h"
#include "ReferenceSkeleton.h"
#include "TargetInterfaces/MeshTargetInterfaceTypes.h"

#include "SKMBackedDynaMeshComponent.generated.h"

#define UE_API SKELETALMESHMODELINGTOOLS_API


namespace UE::Geometry
{
	class FMeshPlanarSymmetry;
	struct FDynamicSubmesh3;
	class FGroupTopology;
}

namespace SkeletalMeshToolsHelper
{
	class FMeshMorphTargetChange;
}

class USkeletonModifier;

struct FTransactionContext;
enum class ETransactionStateEventType : uint8;


UCLASS(MinimalAPI, Transient)
class USkeletalMeshBackedDynamicMeshComponent :
	public UDynamicMeshComponent
{
	GENERATED_BODY()
public:	
	
	struct FSkeletonChangeTracker
	{
		void Init(int32 NumBones);
		void HandleSkeletonChanged(const TArray<int32> ToolBoneIndexTracker);
		int32 GetChangeCount() const;
		const TArray<int32>& GetBoneIndexTracker() const;

	private:
		// Used to update retarget settings
		TArray<int32> BoneIndexTracker;

		int32 ChangeCount = 0;
	};

	struct FMorphTargetChangeTracker
	{
		void Init(const TArray<FName> ExistingMorphTargets);
		void HandleRenameMorphTarget(FName CurrentName, FName NewName);
		void HandleRemoveMorphTarget(FName Name);
		void HandleAddMorphTarget(FName Name);
		void HandleEditMorphTarget(FName Name);
		FName GetCurrentMorphTargetName(FName OriginalName) const;
		FName GetOriginalMorphTargetName(FName CurrentName) const;
		const TSet<FName>& GetEditedMorphTargets() const;
		struct FNameInfo
		{
			FName OldName;
			FName NewName;
		};
		TArray<FNameInfo> GetCurvesToRename() const;
		TArray<FName> GetCurvesToRemove() const;
		TArray<FName> GetCurvesToAdd() const;

		TArray<FName> GetCurrentMorphTargetNames() const;
	
	private:
		TMap<FName, FName> OriginalNameToCurrentName;
		TMap<FName, FName> CurrentNameToOriginalName;
		TSet<FName> EditedMorphTargets;

	};

	// Describes what a mesh change touched, so listeners can skip work that doesn't depend on it.
	enum class EChangeFlags : uint8
	{
		None = 0,
		// Only morph target deltas changed; topology and all other attributes are untouched.
		MorphTargetDeltas = 1 << 0,
		// Anything may have changed; listeners should treat the mesh as replaced.
		GeneralEdit = 1 << 1,
	};
	FRIEND_ENUM_CLASS_FLAGS(EChangeFlags);
	

	EMeshLODIdentifier Init(USkeletalMesh* InSkeletalMesh, EMeshLODIdentifier InLOD);
	EMeshLODIdentifier GetLOD() const;
	bool CommitToSkeletalMesh();

	// Shows the opaque white the skinned renderer does when the asset has no vertex colors.
	// Render-only, so it does not override the skeletal mesh data.
	static void ApplySkinnedVertexColorParity(UDynamicMeshComponent& InComponent, const USkeletalMesh& InSkeletalMesh);

	void DiscardChanges();

	void MarkDirty();
	void HandleSkeletonChange(USkeletonModifier* InModifier);
	void ForwardVisibilityChangeRequest(bool bInVisible);

	// Returns false if the edit was rejected and the mesh is unchanged.
	bool HandleGeometryUpdate(
		const FName EditingMorphTargetName,
		const FDynamicMesh3& PosedMesh,
		const TArray<int32>* TransformedEditingMeshVertices,
		const TArray<FMatrix>& BoneMatrices,
		const TMap<FName, float>& MorphTargetWeights,
		const UE::Geometry::FDynamicSubmesh3* InSubmesh = nullptr
		);

	FName AddMorphTarget(FName InName);
	TArray<FName> AddMorphTargetsIfMissing(const TArray<FName>& Names);
	FName RenameMorphTarget(FName InOldName, FName InNewName);
	void RemoveMorphTargets(const TArray<FName>& InNames);
	TArray<FName> DuplicateMorphTargets(const TArray<FName>& InNames);
	void MirrorMorphTargets(const TArray<FName>& InNames);
	void FlipMorphTargets(const TArray<FName>& InNames);
	FName MergeMorphTargets(const TArray<FName>& InNames);
	void  ApplyWeightToMorphTarget(FName InName, float InWeight);
	void GenerateFlippedMorphTargets(const TArray<TPair<FName, FName>>& InPairs);

	void MarkMorphTargetEdited(FName InName);
	
	const FSkeletonChangeTracker& GetSkeletonChangeTracker() const {return Trackers.SkeletonChangeTracker;}
	const FMorphTargetChangeTracker& GetMorphTargetChangeTracker() const {return Trackers.MorphTargetChangeTracker;}
	const FReferenceSkeleton& GetRefSkeleton() const {return Trackers.RefSkeleton;}
	const TArray<FTransform>& GetComponentSpaceBoneTransformsRefPose() const {return Trackers.ComponentSpaceBoneTransformsRefPose;}

	bool IsSkeletonDirty() const;
	bool IsDirty() const;
	int32 GetChangeCount() const;
	

	USkeletalMesh* GetSkeletalMesh() const;

	const UE::Geometry::FGroupTopology& GetGroupTopology();

	// Lazily rebuilds when base geometry changes; pointer is invalidated by such edits.
	const UE::Geometry::FMeshPlanarSymmetry* GetBaseMeshSymmetry();

	// Returns true if the bone is weighted
	bool IsBoneWeighted(FName BoneName);
	
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRequestingVisibilityChange, bool);
	FOnRequestingVisibilityChange& GetOnRequestingVisibilityChange() {return OnRequestingVisibilityChangeDelegate;}

	// Set before expected asset changes (commit, undo/redo of commit).
	// Checked for re-entrancy in CommitToSkeletalMesh.
	// Checked and cleared by HandleSkeletalMeshChanged to distinguish our own changes from external ones.
	bool IsExpectingAssetChange() const { return bExpectAssetChange; }
	void ClearExpectAssetChange() { bExpectAssetChange = false; }

	void FlushPendingEvents();
	// Broadcasts the union of change flags accumulated since the last flush.
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnChanged, EChangeFlags);
	FOnChanged& OnChanged() {return OnChangedEvent; };
	FSimpleMulticastDelegate& OnSkeletonChanged() {return OnSkeletonChangedEvent; };

	virtual void BeginDestroy() override;
protected:
	void ResetTrackersDirect();
	FName GetAvailableMorphTargetName(FName InNewName, FName InOldName = NAME_None) const;
	EMeshLODIdentifier GetValidEditingLOD(EMeshLODIdentifier InLOD) const;

	// Direct mesh-mutation primitives. Caller is responsible for opening FChangeScope, running EditMesh
	// once for the whole batch, and calling MarkDirtyDirect afterwards. Trackers are updated here so
	// subsequent Direct calls in the same batch see the new state.
	FName AddMorphTargetDirect(FDynamicMesh3& Mesh, FName InName);
	FName RenameMorphTargetDirect(FDynamicMesh3& Mesh, FName InOldName, FName InNewName);
	void RemoveMorphTargetsDirect(FDynamicMesh3& Mesh, const TArray<FName>& InNames);
	TArray<FName> DuplicateMorphTargetsDirect(FDynamicMesh3& Mesh, const TArray<FName>& InNames);
	void MirrorMorphTargetsDirect(FDynamicMesh3& Mesh, const TArray<FName>& InNames);
	void FlipMorphTargetsDirect(FDynamicMesh3& Mesh, const TArray<FName>& InNames);
	FName MergeMorphTargetsDirect(FDynamicMesh3& Mesh, const TArray<FName>& InNames);
	void ApplyWeightToMorphTargetDirect(FDynamicMesh3& Mesh, FName InName, float InWeight);

	TSharedPtr<FDynamicMesh3> GetMeshCopy();
	void MarkDirtyDirect();

	struct FWeightedBonesTracker
	{
		bool IsBoneWeighted(FName BoneName) const;
		bool IsUpToDate(int32 InChangeCount) const;
		void Rebuild(int32 InChangeCount, const FDynamicMesh3& Mesh, const FReferenceSkeleton& RefSkeleton);
		void Reset();

	private:
		// Derived from the mesh; rebuilt when BuiltAtChangeCount no longer matches Trackers.ChangeCount
		TSet<FName> WeightedBones;
		int32 BuiltAtChangeCount = -1;
	};

	struct FTrackers
	{
		TSharedPtr<FDynamicMesh3> InitialAssetMesh;
		
		int32 ChangeCount = 0;
		
		FReferenceSkeleton RefSkeleton;
		TArray<FTransform> ComponentSpaceBoneTransformsRefPose;
		FSkeletonChangeTracker SkeletonChangeTracker;
		FMorphTargetChangeTracker MorphTargetChangeTracker;
		FWeightedBonesTracker WeightedBonesTracker;
	};

	FTrackers Trackers;

	TWeakObjectPtr<USkeletalMesh> WeakSkeletalMesh;
	EMeshLODIdentifier LOD = EMeshLODIdentifier::LOD0;
	int32 LODIndex = 0;

	bool bExpectAssetChange = false;
	
	EChangeFlags PendingChangeFlags = EChangeFlags::None;
	FOnChanged OnChangedEvent;
	bool bPendingSkeletonChangeEvent = false;
	FSimpleMulticastDelegate OnSkeletonChangedEvent;

	FOnRequestingVisibilityChange OnRequestingVisibilityChangeDelegate;

	// Fires pending change events when the containing transaction settles (forward commit,
	// undo/redo replay, or cancel). Replaces the previous Tick-driven flush so observers
	// see a coherent post-transaction state before subsequent code reads it.
	void OnTransactionStateChanged(const FTransactionContext& Context, ETransactionStateEventType EventType);
	FDelegateHandle TransactionStateChangedHandle;

	class FTrackerChange : public FToolCommandChange
	{
	public:
		FTrackers OldTrackers;
		FTrackers NewTrackers;
		bool bIsCommitChange = false;
		EChangeFlags ChangeFlags = EChangeFlags::GeneralEdit;
		FTrackerChange(USkeletalMeshBackedDynamicMeshComponent* InComponent);
		virtual FString ToString() const override;
		virtual void Apply(UObject* Object) override;
		virtual void Revert(UObject* Object) override;
		void Close(USkeletalMeshBackedDynamicMeshComponent* InComponent);	
		
		bool ShouldEnqueueMeshChangedEvent() const;
		bool ShouldEnqueueSkeletonChangedEvent() const;
	};
	
	// Records into current Transaction if there is one
	class FChangeScope 
	{
	public:
		FChangeScope(USkeletalMeshBackedDynamicMeshComponent* InComponent, bool bInRecordMeshChange = true, EChangeFlags InChangeFlags = EChangeFlags::GeneralEdit);
		~FChangeScope();

		void MarkAsCommitChange();

	private:
		TUniquePtr<FTrackerChange> TrackerChange;
		TSharedPtr<FDynamicMesh3> OldMesh;
		TSharedPtr<FDynamicMesh3> NewMesh;

		USkeletalMeshBackedDynamicMeshComponent* Component = nullptr;
		bool bRecordMeshChange = false;

		friend class FTrackerChange;
	};

	class FTrackerChangeScope : public FChangeScope
	{
	public:
		FTrackerChangeScope(USkeletalMeshBackedDynamicMeshComponent* InComponent, EChangeFlags InChangeFlags = EChangeFlags::GeneralEdit) : FChangeScope(InComponent, false, InChangeFlags) {}
	};

	class FMorphTargetChangeScope
	{
	public:
		FMorphTargetChangeScope(USkeletalMeshBackedDynamicMeshComponent* InComponent, FName InMorphTargetName, const TArray<int32>& InVertices);
		~FMorphTargetChangeScope();

	private:
		TOptional<FTrackerChangeScope> TrackerChangeScope;
		TUniquePtr<SkeletalMeshToolsHelper::FMeshMorphTargetChange> MorphTargetChange;

		USkeletalMeshBackedDynamicMeshComponent* Component = nullptr;
	};


	
	friend class FChangeScope;
	friend class FMorphTargetChangeScope;
	friend class FTrackerChange;

	// Symmetry and group topology are dropped here rather than tracked with counters: every way the mesh changes,
	// including tool commits that reallocate it and undo/redo, ends in a UDynamicMesh change broadcast.
	void HandleMeshObjectChanged(UDynamicMesh* ChangedMeshObject, FDynamicMeshChangeInfo ChangeInfo);
	FDelegateHandle MeshObjectChangedHandleForCaches;

	// Query only symmetry, not allow to modify mesh
	TPimplPtr<UE::Geometry::FMeshPlanarSymmetry> ReadOnlySymmetry;
	void UpdateSymmetryIfNeeded();

	// Cached group topology, lazily built and dropped when base geometry may have changed
	TPimplPtr<UE::Geometry::FGroupTopology> CachedGroupTopology;
	void UpdateGroupTopologyIfNeeded();

	// Rebuilds the weighted-bones tracker when the change count has moved since the last build.
	void UpdateWeightedBonesIfNeeded();
};

ENUM_CLASS_FLAGS(USkeletalMeshBackedDynamicMeshComponent::EChangeFlags);

#undef UE_API
