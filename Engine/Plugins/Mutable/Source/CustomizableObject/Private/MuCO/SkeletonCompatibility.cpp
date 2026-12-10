// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/SkeletonCompatibility.h"

#include "Animation/Skeleton.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Optional.h"
#include "MuR/MutableTrace.h"
#include "ReferenceSkeleton.h"

namespace UE::Mutable::Private
{
	ESkeletonCompatibility GetSkeletonCompatibility(TConstArrayView<const FReferenceSkeleton*> RefSkeletons, FSkeletonIncompatibility* OutIncompatibility)
	{
		MUTABLE_CPUPROFILER_SCOPE(GetSkeletonCompatibility);

		const int32 NumSkeletons = RefSkeletons.Num();
		if (NumSkeletons < 2)
		{
			return ESkeletonCompatibility::Compatible;
		}

		const auto SetIncompatibility = [OutIncompatibility](FName BoneName, int32 SkeletonIndexA, int32 SkeletonIndexB)
		{
			if (OutIncompatibility)
			{
				OutIncompatibility->BoneName = BoneName;
				OutIncompatibility->SkeletonIndexA = SkeletonIndexA;
				OutIncompatibility->SkeletonIndexB = SkeletonIndexB;
			}
		};

		// Unset for the root, not NAME_None: a bone can be named "None", and its children must not match a root.
		const auto GetParentName = [](const TArray<FMeshBoneInfo>& Bones, const FMeshBoneInfo& Bone) -> TOptional<FName>
		{
			if (Bone.ParentIndex == INDEX_NONE)
			{
				return {};
			}

			return Bones[Bone.ParentIndex].Name;
		};

		// The largest skeleton is the base: its own name-to-index map tells whether a bone is in it, and with which parent,
		// without building a map of our own.
		int32 BaseIndex = 0;
		for (int32 SkeletonIndex = 0; SkeletonIndex < NumSkeletons; ++SkeletonIndex)
		{
			check(RefSkeletons[SkeletonIndex]);
			if (RefSkeletons[SkeletonIndex]->GetRawBoneNum() > RefSkeletons[BaseIndex]->GetRawBoneNum())
			{
				BaseIndex = SkeletonIndex;
			}
		}

		const FReferenceSkeleton& BaseRefSkeleton = *RefSkeletons[BaseIndex];
		const TArray<FMeshBoneInfo>& BaseBones = BaseRefSkeleton.GetRawRefBoneInfo();
		if (BaseBones.IsEmpty())
		{
			return ESkeletonCompatibility::Compatible;
		}

		// Bones not in the base, with the parent and skeleton they were first found in. The last skeleton doesn't add to it:
		// no skeleton after it can be compared against them.
		struct FExtraBone
		{
			TOptional<FName> ParentName;
			int32 SkeletonIndex = INDEX_NONE;
		};
		TMap<FName, FExtraBone> ExtraBones;
		const int32 LastIndex = BaseIndex == NumSkeletons - 1 ? NumSkeletons - 2 : NumSkeletons - 1;

		// Comparing each bone's parent name is enough: parents come before their children, so if every shared bone has the
		// same parent everywhere, its whole chain up to the root is the same everywhere too.
		for (int32 SkeletonIndex = 0; SkeletonIndex < NumSkeletons; ++SkeletonIndex)
		{
			const FReferenceSkeleton& RefSkeleton = *RefSkeletons[SkeletonIndex];
			if (&RefSkeleton == &BaseRefSkeleton)
			{
				continue;
			}

			const TArray<FMeshBoneInfo>& Bones = RefSkeleton.GetRawRefBoneInfo();
			for (const FMeshBoneInfo& Bone : Bones)
			{
				const TOptional<FName> ParentName = GetParentName(Bones, Bone);

				// Not FindRawBoneIndex: it never finds a bone named "None".
				if (const int32* BaseBoneIndex = BaseRefSkeleton.GetRawNameToIndexMap().Find(Bone.Name))
				{
					if (GetParentName(BaseBones, BaseBones[*BaseBoneIndex]) != ParentName)
					{
						SetIncompatibility(Bone.Name, BaseIndex, SkeletonIndex);
						return ESkeletonCompatibility::DifferentBoneParent;
					}
				}
				else if (const FExtraBone* ExtraBone = ExtraBones.Find(Bone.Name))
				{
					if (ExtraBone->ParentName != ParentName)
					{
						SetIncompatibility(Bone.Name, ExtraBone->SkeletonIndex, SkeletonIndex);
						return ESkeletonCompatibility::DifferentBoneParent;
					}
				}
				else if (SkeletonIndex != LastIndex)
				{
					ExtraBones.Add(Bone.Name, FExtraBone{ ParentName, SkeletonIndex });
				}
			}
		}

		for (int32 SkeletonIndex = 0; SkeletonIndex < NumSkeletons; ++SkeletonIndex)
		{
			const TArray<FMeshBoneInfo>& Bones = RefSkeletons[SkeletonIndex]->GetRawRefBoneInfo();
			if (!Bones.IsEmpty() && Bones[0].Name != BaseBones[0].Name)
			{
				SetIncompatibility(Bones[0].Name, BaseIndex, SkeletonIndex);
				return ESkeletonCompatibility::DifferentRootBone;
			}
		}

		return ESkeletonCompatibility::Compatible;
	}

	bool AreSkeletalMeshesCompatible(const USkeletalMesh& MeshA, const USkeletalMesh& MeshB)
	{
		const auto AreCompatible = [](const FReferenceSkeleton& RefSkeletonA, const FReferenceSkeleton& RefSkeletonB)
		{
			const FReferenceSkeleton* RefSkeletons[] = { &RefSkeletonA, &RefSkeletonB };
			return GetSkeletonCompatibility(RefSkeletons) == ESkeletonCompatibility::Compatible;
		};

		// MergeSkeletons fails if any skeleton is null.
		const USkeleton* SkeletonA = MeshA.GetSkeleton();
		const USkeleton* SkeletonB = MeshB.GetSkeleton();
		if (!SkeletonA || !SkeletonB)
		{
			return false;
		}

		return SkeletonA == SkeletonB || AreCompatible(SkeletonA->GetReferenceSkeleton(), SkeletonB->GetReferenceSkeleton());
	}
}
