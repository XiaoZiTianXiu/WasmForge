// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFBlendTwoUtils.h"

#include "EngineLogs.h"
#include "UAF/Attributes/AttributeSetIndex.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/Transformers/BoneSpace.h"

namespace UE::UAF
{
	void FUAFBlendTwoUtils::InitEmptyInput(FPoseValueBundle& EmptyInput, const FValueSpace& OtherSpace)
	{
		// The empty input takes the other input's space, so the blend does not need to convert it.
		// An additive identity is valid in any space.
		if (OtherSpace.IsAdditive())
		{
			EmptyInput.InitPoseWithValueSpace(OtherSpace);
			return;
		}

		// Only local space builds a reference pose, so a non-additive input starts local and converts from there.
		EmptyInput.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
		if (!CanConvertSpace(OtherSpace) || !CanConvertBoneSpace(EmptyInput.GetNamedSet()))
		{
			return;
		}

		ConvertRotationSpace(EmptyInput, GetRotationFlags(OtherSpace));
		if (OtherSpace.GetType() == EValueSpaceType::Mixed && EnumHasAnyFlags(OtherSpace.GetMixedSpaceFlags(), EMixedSpaceFlags::MeshScale))
		{
			Transformers::FBoneSpace::LocalToMeshScale(EmptyInput, EmptyInput);
		}
	}

	FPoseValueBundleCoWRef& FUAFBlendTwoUtils::PrepareBlend(const FUAFRotationBlendSpaces& Spaces, FPoseValueBundleCoWRef& InputRefA, FPoseValueBundleCoWRef& InputRefB)
	{
		if (Spaces.RotationSpaceB != Spaces.BlendRotationSpace)
		{
			ConvertRotationSpace(InputRefB.GetMutable(), Spaces.BlendRotationSpace);
		}

		// A converted input is already writable, so it takes the output. Otherwise the cheapest input to write takes it.
		if (Spaces.RotationSpaceA != Spaces.BlendRotationSpace)
		{
			ConvertRotationSpace(InputRefA.GetMutable(), Spaces.BlendRotationSpace);
			return InputRefA;
		}
		return FindMutableCoWRef(InputRefB, InputRefA);
	}

	void FUAFBlendTwoUtils::ConvertOutputBack(const FUAFRotationBlendSpaces& Spaces, FPoseValueBundle& Output)
	{
		if (Spaces.RotationSpaceA != Spaces.BlendRotationSpace)
		{
			ConvertRotationSpace(Output, Spaces.RotationSpaceA);
		}
	}

	bool FUAFBlendTwoUtils::IsLocalOrMixed(const FValueSpace& Space)
	{
		return Space.GetType() == EValueSpaceType::Local || Space.GetType() == EValueSpaceType::Mixed;
	}

	bool FUAFBlendTwoUtils::CanConvertSpace(const FValueSpace& Space)
	{
		return !Space.IsAdditive() && IsLocalOrMixed(Space);
	}

	EMixedSpaceFlags FUAFBlendTwoUtils::GetRotationFlags(const FValueSpace& Space)
	{
		return Space.GetType() == EValueSpaceType::Mixed ? (Space.GetMixedSpaceFlags() & RotationSpaceFlags) : EMixedSpaceFlags::None;
	}

	bool FUAFBlendTwoUtils::HaveSameSpaceApartFromRotation(const FValueSpace& SpaceA, const FValueSpace& SpaceB)
	{
		if (!IsLocalOrMixed(SpaceA) || !IsLocalOrMixed(SpaceB))
		{
			return SpaceA == SpaceB;
		}

		const EMixedSpaceFlags OtherFlagsA = SpaceA.GetType() == EValueSpaceType::Mixed ? (SpaceA.GetMixedSpaceFlags() & ~RotationSpaceFlags) : EMixedSpaceFlags::None;
		const EMixedSpaceFlags OtherFlagsB = SpaceB.GetType() == EValueSpaceType::Mixed ? (SpaceB.GetMixedSpaceFlags() & ~RotationSpaceFlags) : EMixedSpaceFlags::None;
		return OtherFlagsA == OtherFlagsB && SpaceA.IsAdditive() == SpaceB.IsAdditive();
	}

	void FUAFBlendTwoUtils::ConvertRotationSpace(FPoseValueBundle& Pose, EMixedSpaceFlags TargetRotationSpace)
	{
		const EMixedSpaceFlags CurrentRotationSpace = GetRotationFlags(Pose.GetValueSpace());
		if (CurrentRotationSpace == TargetRotationSpace)
		{
			return;
		}

		// FBoneSpace only converts between local space and one other space, so mesh to root goes through local space.
		if (CurrentRotationSpace == EMixedSpaceFlags::MeshRotation)
		{
			Transformers::FBoneSpace::MeshRotationToLocal(Pose, Pose);
		}
		else if (CurrentRotationSpace == EMixedSpaceFlags::RootRotation)
		{
			Transformers::FBoneSpace::RootRotationToLocal(Pose, Pose);
		}

		if (TargetRotationSpace == EMixedSpaceFlags::MeshRotation)
		{
			Transformers::FBoneSpace::LocalToMeshRotation(Pose, Pose);
		}
		else if (TargetRotationSpace == EMixedSpaceFlags::RootRotation)
		{
			Transformers::FBoneSpace::LocalToRootRotation(Pose, Pose);
		}
	}

	bool FUAFBlendTwoUtils::CanConvertBoneSpace(const FNamedSetSchema& NamedSet)
	{
		if (const FTypedSetSchema* BoneSet = NamedSet.FindTypedSet<FBoneTransformAnimationAttribute>())
		{
			for (FAttributeSetIndex BoneIndex(1); BoneIndex < BoneSet->Num(); ++BoneIndex)
			{
				if (!BoneSet->GetParentIndex(BoneIndex).IsValid())
				{
					return false;
				}
			}
		}
		return true;
	}

	FUAFRotationBlendSpaces FUAFBlendTwoUtils::ResolveSpaces(EUAFBlendRotationSpace RotationSpace, const FPoseValueBundle& InputA, const FPoseValueBundle& InputB, TNotNull<const TCHAR*> OpName)
	{
		FUAFRotationBlendSpaces Spaces;
		Spaces.RotationSpaceA = GetRotationFlags(InputA.GetValueSpace());
		Spaces.RotationSpaceB = GetRotationFlags(InputB.GetValueSpace());

		// Spaces that differ in more than rotation, such as one additive input, never blend, so they skip the fallback below.
		if (!HaveSameSpaceApartFromRotation(InputA.GetValueSpace(), InputB.GetValueSpace()))
		{
			return Spaces;
		}

		// Additives cannot change space, so the option does not apply to them.
		if (InputA.GetValueSpace().IsAdditive())
		{
			Spaces.BlendRotationSpace = Spaces.RotationSpaceA;
			Spaces.bSpacesCompatible = Spaces.RotationSpaceA == Spaces.RotationSpaceB;
			return Spaces;
		}

		switch (RotationSpace)
		{
		case EUAFBlendRotationSpace::Local:
			Spaces.BlendRotationSpace = EMixedSpaceFlags::None;
			break;
		case EUAFBlendRotationSpace::Mesh:
			Spaces.BlendRotationSpace = EMixedSpaceFlags::MeshRotation;
			break;
		case EUAFBlendRotationSpace::Root:
			Spaces.BlendRotationSpace = EMixedSpaceFlags::RootRotation;
			break;
		case EUAFBlendRotationSpace::Auto:
			Spaces.BlendRotationSpace = Spaces.RotationSpaceB;
			break;
		}

		// Inputs that already share the blend space never pay for the bone parent check.
		const bool bNeedsConversion = Spaces.BlendRotationSpace != Spaces.RotationSpaceA || Spaces.BlendRotationSpace != Spaces.RotationSpaceB;
		if (bNeedsConversion && !(CanConvertSpace(InputA.GetValueSpace()) && CanConvertSpace(InputB.GetValueSpace())
			&& CanConvertBoneSpace(InputA.GetNamedSet())))
		{
			// The fallback only blends when the inputs already share a rotation space. Otherwise the op reports the mismatch.
			Spaces.BlendRotationSpace = Spaces.RotationSpaceA;
			if (Spaces.RotationSpaceB != Spaces.RotationSpaceA)
			{
				return Spaces;
			}

			UE_LOGF(LogAnimation, Warning, "%ls: the poses cannot change bone space (not local or mixed, or a bone's parent is not in the set), so the blend does not convert them.", static_cast<const TCHAR*>(OpName));
		}

		Spaces.bSpacesCompatible = true;
		return Spaces;
	}
}
