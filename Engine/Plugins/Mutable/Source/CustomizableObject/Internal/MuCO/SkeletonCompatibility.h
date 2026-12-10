// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "UObject/NameTypes.h"

class USkeletalMesh;
struct FReferenceSkeleton;

#define UE_API CUSTOMIZABLEOBJECT_API

namespace UE::Mutable::Private
{
	enum class ESkeletonCompatibility : uint8
	{
		Compatible,

		/** A bone has a different parent in two of the skeletons. */
		DifferentBoneParent,

		/** No bone has a different parent, but two of the skeletons have different root bones, so their bones don't form a single tree. */
		DifferentRootBone,
	};

	/** Where the incompatibility returned by GetSkeletonCompatibility was found. */
	struct FSkeletonIncompatibility
	{
		/** DifferentBoneParent: the bone with different parents. DifferentRootBone: the root bone of SkeletonIndexB. */
		FName BoneName;

		/** Indices into the skeletons passed to GetSkeletonCompatibility. */
		int32 SkeletonIndexA = INDEX_NONE;
		int32 SkeletonIndexB = INDEX_NONE;
	};

	/**
	 * Whether the bone hierarchies of RefSkeletons merge into a single tree: every bone shared by two or more of them has
	 * the same parent in all of them, and they all have the same root bone. Bone parents are checked first, so
	 * DifferentRootBone is only returned when no bone has different parents.
	 *
	 * Takes reference skeletons, not USkeletons, so it can check USkeletons (USkeleton::GetReferenceSkeleton) or skeletal
	 * meshes (USkeletalMesh::GetRefSkeleton). Meshes on the same USkeleton can disagree on a bone's parent with
	 * a.Skeleton.AllowIncompatibleSkeletalMeshMerge.
	 *
	 * Does not log. Returns on the first incompatibility found. Skeletons with no bones are ignored. Doesn't allocate for
	 * two skeletons, or when every skeleton only has bones that the largest one has.
	 *
	 * @param RefSkeletons			Skeletons to check. Must not contain null.
	 * @param OutIncompatibility	Optional. If not compatible, set to where the incompatibility was found.
	 */
	[[nodiscard]] UE_API ESkeletonCompatibility GetSkeletonCompatibility(TConstArrayView<const FReferenceSkeleton*> RefSkeletons, FSkeletonIncompatibility* OutIncompatibility = nullptr);

	/**
	 * Whether Mutable can merge two skeletal meshes: both have a USkeleton, and GetSkeletonCompatibility returns Compatible
	 * for their USkeletons (what MergeSkeletons merges, which can have bones the meshes don't use). Meshes on the same
	 * USkeleton are always compatible.
	 *
	 * The meshes' own reference skeletons are not checked: they can differ from their USkeleton's with
	 * a.Skeleton.AllowIncompatibleSkeletalMeshMerge.
	 *
	 * Does not log or allocate.
	 */
	[[nodiscard]] UE_API bool AreSkeletalMeshesCompatible(const USkeletalMesh& MeshA, const USkeletalMesh& MeshB);
}

#undef UE_API
