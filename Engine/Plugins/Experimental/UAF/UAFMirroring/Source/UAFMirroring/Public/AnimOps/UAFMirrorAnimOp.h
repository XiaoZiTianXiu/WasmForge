// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UObject/ObjectPtr.h"

#include "UAFMirrorAnimOp.generated.h"

#define UE_API UAFMIRRORING_API

class USkeletalMesh;
class USkeleton;
class UMirrorDataTable;

struct FTransformAnimationAttribute;

namespace UE::UAF
{
	template<class InValueType> class TUnboundValueMap;
	struct FUAFPoseAttributeRequestsView;

	class FPoseValueBundle;
	
	// Mirror pass cache
	struct FUAFMirrorAnimOpCache
	{
		TArray<int32> SkeletonBoneIndexToMirroredMap;
		TArray<FQuat> MeshSpaceRefRotations;
		TArray<FQuat> MeshSpaceRefRotationCorrections;
		TArray<TPair<FName, FName>> MirrorCurvePairs;  // deduplicated, self-mirrors excluded
		TWeakObjectPtr<const USkeletalMesh> CachedSkeletalMesh;
		TWeakObjectPtr<const UMirrorDataTable> CachedMirrorTable;

		// Skeleton GUIDs when the cache was built. A skeleton hierarchy change regenerates them and moves skeleton bone indices.
		FGuid CachedSkeletonGuid;
		FGuid CachedVirtualBoneGuid;

		bool IsValid() const
		{
			return CachedSkeletalMesh.IsValid() && CachedMirrorTable.IsValid() && !SkeletonBoneIndexToMirroredMap.IsEmpty();
		}

		// True if the cache was built from these assets and from the current hierarchy of the skeleton
		UE_API bool IsUpToDate(const USkeletalMesh* InSkeletalMesh, const UMirrorDataTable* InMirrorTable, const FGuid& InSkeletonGuid, const FGuid& InVirtualBoneGuid) const;

		void Clear()
		{
			SkeletonBoneIndexToMirroredMap.Reset();
			MeshSpaceRefRotations.Reset();
			MeshSpaceRefRotationCorrections.Reset();
			MirrorCurvePairs.Reset();
			CachedSkeletalMesh.Reset();
			CachedMirrorTable.Reset();
			CachedSkeletonGuid.Invalidate();
			CachedVirtualBoneGuid.Invalidate();
		}
	};
	
	// AnimOp that mirrors an input's bones, curves, notifies and attributes.
	USTRUCT()
	struct FUAFMirrorAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY();
		UAF_DECLARE_ANIMOP(FUAFMirrorAnimOp);
		
		UE_API FUAFMirrorAnimOp();

		// Initializes the AnimOp
		UE_API void Initialize(TObjectPtr<UMirrorDataTable> InMirrorDataTable, bool bInShouldMirror = true, bool bInShouldMirrorBones = true, bool bInShouldMirrorCurves = true, bool bInShouldMirrorAttributes = true);

		// Returns whether the mirror pass will be performed
		bool GetShouldMirror() const;

		// Returns the mirror data table
		const UMirrorDataTable* GetMirrorDataTable() const;

		// Returns whether bone transforms will be mirrored
		bool GetShouldMirrorBones() const;

		// Returns whether animation curves will be mirrored
		bool GetShouldMirrorCurves() const;

		// Returns whether attributes will be mirrored
		bool GetShouldMirrorAttributes() const;

		// Sets whether the mirror pass will be performed
		void SetShouldMirror(bool bInShouldMirror);

		// Sets the mirror data table
		void SetMirrorDataTable(TObjectPtr<UMirrorDataTable> InMirrorDataTable);

		// Sets whether bone transforms will be mirrored
		void SetShouldMirrorBones(bool bInShouldMirrorBones);

		// Sets whether animation curves will be mirrored
		void SetShouldMirrorCurves(bool bInShouldMirrorCurves);

		// Sets whether attributes will be mirrored
		void SetShouldMirrorAttributes(bool bInShouldMirrorAttributes);

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// The requests whose results this op mirrors with the pose. See FUAFMirrorNode.
		void SetPoseAttributeRequestsView(const FUAFPoseAttributeRequestsView* InRequestsView) { PoseAttributeRequestsView = InRequestsView; }
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;
		UE_API virtual void EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Synchronization) override;

	protected:
		
		// SETUP PARAMETERS
		
		// Whether to perform mirror pass
		UPROPERTY(VisibleAnywhere, Category = Settings, meta=(DisplayName = "Mirror"))
		bool bShouldMirror = true;

		// Data table to map bones/curves/notifies/markers/etc to their mirrored counterpart
		UPROPERTY(VisibleAnywhere, Category = Settings)
		TObjectPtr<UMirrorDataTable> MirrorDataTable = nullptr;
		
		// FILTER PARAMETERS
		
		// Whether to mirror bone transforms
		UPROPERTY(VisibleAnywhere, Category = Channels, meta=(DisplayName = "Bones"))
		bool bShouldMirrorBones = true;

		// Whether to mirror animation curves
		UPROPERTY(VisibleAnywhere, Category = Channels, meta=(DisplayName = "Curves"))
		bool bShouldMirrorCurves = true;

		// Whether to mirror attributes
		UPROPERTY(VisibleAnywhere, Category = Channels, meta=(DisplayName = "Attributes"))
		bool bShouldMirrorAttributes = true;
		
		// @todo: Self-blend support (leverage blend stack)
		
		// MIRROR PASS DATA
		
		FUAFMirrorAnimOpCache Cache;
		
		// MIRROR PASS METHODS
		
		// Ensures Cache is up to date for the given skeletal mesh; rebuilds on staleness.
		void EnsureCache(const USkeletalMesh* SkeletalMesh);

		// Applies in-place bone mirroring to Pose using the pre-built Cache.
		void MirrorBones(FPoseValueBundle& Pose, const USkeleton* Skeleton);

		// Swaps FFloatAnimationAttribute values for each mirrored curve pair in Cache.MirrorCurvePairs.
		void MirrorCurves(FPoseValueBundle& Pose);

		// Mirrors FTransformAnimationAttribute entries with an axis reflection: the root motion delta, and the results of
		// the pose attribute requests made above this op, which are relative to the current root as well.
		void MirrorAttributes(FPoseValueBundle& Pose, const USkeleton* Skeleton) const;

		// The pose attribute requests made above the owning node, whose results pass through this op. Set by the node each update.
		const FUAFPoseAttributeRequestsView* PoseAttributeRequestsView = nullptr;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline bool FUAFMirrorAnimOp::GetShouldMirror() const
	{
		return bShouldMirror;
	}

	inline const UMirrorDataTable* FUAFMirrorAnimOp::GetMirrorDataTable() const
	{
		return MirrorDataTable;
	}

	inline bool FUAFMirrorAnimOp::GetShouldMirrorBones() const
	{
		return bShouldMirrorBones;
	}

	inline bool FUAFMirrorAnimOp::GetShouldMirrorCurves() const
	{
		return bShouldMirrorCurves;
	}

	inline bool FUAFMirrorAnimOp::GetShouldMirrorAttributes() const
	{
		return bShouldMirrorAttributes;
	}

	inline void FUAFMirrorAnimOp::SetShouldMirror(bool bInShouldMirror)
	{
		bShouldMirror = bInShouldMirror;
	}

	inline void FUAFMirrorAnimOp::SetMirrorDataTable(TObjectPtr<UMirrorDataTable> InMirrorDataTable)
	{
		MirrorDataTable = InMirrorDataTable;
	}

	inline void FUAFMirrorAnimOp::SetShouldMirrorBones(bool bInShouldMirrorBones)
	{
		bShouldMirrorBones = bInShouldMirrorBones;
	}

	inline void FUAFMirrorAnimOp::SetShouldMirrorCurves(bool bInShouldMirrorCurves)
	{
		bShouldMirrorCurves = bInShouldMirrorCurves;
	}

	inline void FUAFMirrorAnimOp::SetShouldMirrorAttributes(bool bInShouldMirrorAttributes)
	{
		bShouldMirrorAttributes = bInShouldMirrorAttributes;
	}
}

#undef UE_API