// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/Transformers/BoneSpace.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	namespace
	{
		// Float32 bone transform formats compute in single precision while the expectations below are written in
		// double precision, so the tolerance absorbs the rounding difference
		constexpr float BoneSpaceTolerance = 1.0e-4f;

		FVector GetBoneScale(const FPoseValueBundle& Pose, FAttributeSetIndex BoneIndex)
		{
			return Pose.FindBoneTransforms()->GetValue(BoneIndex).Value.GetScale3D();
		}

		FQuat GetBoneRotation(const FPoseValueBundle& Pose, FAttributeSetIndex BoneIndex)
		{
			return Pose.FindBoneTransforms()->GetValue(BoneIndex).Value.GetRotation();
		}

		// Reports the scale that was actually produced, since a dropped ancestor shows up as a plausible looking
		// number rather than garbage and the difference is what identifies which ancestor went missing
		void CheckBoneScale(const FPoseValueBundle& Pose, FAttributeSetIndex BoneIndex, const FVector& Expected, const TCHAR* What)
		{
			const FVector Actual = GetBoneScale(Pose, BoneIndex);
			CHECK_MESSAGE(FString::Format(TEXT("{0}: expected {1}, got {2}"),
				{ What, *Expected.ToString(), *Actual.ToString() }), Actual.Equals(Expected, BoneSpaceTolerance));
		}
	}

	// FBoneSpace converts a pose between local space and the various mixed spaces. Mesh Rotation Space and Mesh Scale
	// Space are both documented as being relative to the owning component (see EMixedSpaceFlags), so both must fold in
	// the root bone's own contribution. Root Rotation Space is the space that deliberately ignores the root bone, and
	// it is the only one that should substitute the identity for a root parent.
	TEST_CASE("UAF.ValueRuntime.Transformers.BoneSpace", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				// A straight chain so every bone below the root has exactly one ancestor path
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform::Identity);

				// When our modifier is destroyed here, it will rebuild the skeleton
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		const FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

		// The whole chain lives in one set so every bone's parent is resolvable within it
		SetBinding->AddBoneToSet(TEXT("Root"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("Pelvis"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("Spine"), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema* SetAPtr = Schema->FindNamedSet(TEXT("SetA"));
		REQUIRE_MESSAGE("SetA should be valid", SetAPtr != nullptr);
		const FNamedSetSchema& SetA = *SetAPtr;

		const FTypedSetSchema* BoneSet = SetA.FindTypedSet<FBoneTransformAnimationAttribute>();
		REQUIRE_MESSAGE("Bone typed set should be valid", BoneSet != nullptr);

		const FAttributeSetIndex RootIndex = BoneSet->FindIndex(TEXT("Root"));
		const FAttributeSetIndex PelvisIndex = BoneSet->FindIndex(TEXT("Pelvis"));
		const FAttributeSetIndex SpineIndex = BoneSet->FindIndex(TEXT("Spine"));
		REQUIRE_MESSAGE("Every bone should be present in the set", RootIndex.IsValid() && PelvisIndex.IsValid() && SpineIndex.IsValid());

		// Mesh Scale Space is only safe with uniform scale, so every bone carries a uniform local scale.
		// The root is deliberately scaled: it is the contribution the conversion must not drop.
		const double RootLocalScale = 2.0;
		const double PelvisLocalScale = 3.0;
		const double SpineLocalScale = 5.0;

		// Rotations are along for the ride so the scale conversion can be shown not to disturb them, and so the
		// mesh rotation conversion can be checked against the same pose
		const FQuat RootLocalRotation(FVector::ZAxisVector, UE_HALF_PI);
		const FQuat PelvisLocalRotation(FVector::ZAxisVector, UE_HALF_PI);
		const FQuat SpineLocalRotation = FQuat::Identity;

		const FTransform RootLocal(RootLocalRotation, FVector::ZeroVector, FVector(RootLocalScale));
		const FTransform PelvisLocal(PelvisLocalRotation, FVector::ZeroVector, FVector(PelvisLocalScale));
		const FTransform SpineLocal(SpineLocalRotation, FVector::ZeroVector, FVector(SpineLocalScale));

		auto MakeLocalPose = [&](EBoneTransformType TransformType, FPoseValueBundleHeap& OutPose)
			{
				OutPose.Reset(SetA);
				OutPose.SetValueSpace(FValueSpace(EValueSpaceType::Local));

				const FAttributeMappingKey BoneKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute>();
				TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = OutPose.GetBoundValueMaps().FindOrAdd<FBoneTransformAnimationAttribute>(BoneKey, TransformType);
				Bones->FillWithIdentity(false);

				Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ RootLocal });
				Bones->SetValue(PelvisIndex, FBoneTransformAnimationAttribute{ PelvisLocal });
				Bones->SetValue(SpineIndex, FBoneTransformAnimationAttribute{ SpineLocal });
			};

		// Mesh Scale Space holds each bone's scale relative to the owning component, so a bone's converted scale is the
		// product of its own local scale and every ancestor's, the root included. Dropping the root's scale here would
		// leave the root reporting component scale while its children report something else.
		{
			INFO("LocalToMeshScale");

			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FPoseValueBundleHeap LocalPose(SetA);
				MakeLocalPose(TransformType, LocalPose);

				FPoseValueBundleHeap MeshScalePose(SetA);
				Transformers::FBoneSpace::LocalToMeshScale(LocalPose, MeshScalePose);

				CHECK_MESSAGE("Output should be flagged as mesh scale space",
					EnumHasAnyFlags(MeshScalePose.GetValueSpace().GetMixedSpaceFlags(), EMixedSpaceFlags::MeshScale));

				// The root has no parent to fold in, so it keeps its local scale
				CheckBoneScale(MeshScalePose, RootIndex, FVector(RootLocalScale), TEXT("Root should keep its own scale"));

				// A direct child of the root: this is the case the root parent affects
				CheckBoneScale(MeshScalePose, PelvisIndex, FVector(RootLocalScale * PelvisLocalScale), TEXT("Pelvis should fold in the root's scale"));

				// A grandchild, whose parent is not the root, proves the non-root accumulation path is unaffected
				CheckBoneScale(MeshScalePose, SpineIndex, FVector(RootLocalScale * PelvisLocalScale * SpineLocalScale), TEXT("Spine should fold in the whole ancestor chain"));

				// The conversion only touches scale
				CHECK_MESSAGE("Pelvis rotation should be untouched",
					GetBoneRotation(MeshScalePose, PelvisIndex).Equals(PelvisLocalRotation, BoneSpaceTolerance));
			}
		}

		// Component space is the same notion of "relative to the owning component" applied to the whole transform, so
		// with uniform scale it is the oracle for what the scales in mesh scale space should be
		{
			INFO("MeshScaleMatchesComponentSpace");

			FPoseValueBundleHeap LocalPose(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, LocalPose);

			FPoseValueBundleHeap ComponentPose(SetA);
			Transformers::FBoneSpace::LocalToComponent(LocalPose, ComponentPose);

			FPoseValueBundleHeap MeshScalePose(SetA);
			Transformers::FBoneSpace::LocalToMeshScale(LocalPose, MeshScalePose);

			CheckBoneScale(MeshScalePose, RootIndex, GetBoneScale(ComponentPose, RootIndex), TEXT("Root mesh scale should match its component space scale"));
			CheckBoneScale(MeshScalePose, PelvisIndex, GetBoneScale(ComponentPose, PelvisIndex), TEXT("Pelvis mesh scale should match its component space scale"));
			CheckBoneScale(MeshScalePose, SpineIndex, GetBoneScale(ComponentPose, SpineIndex), TEXT("Spine mesh scale should match its component space scale"));
		}

		// MeshScaleToLocal is the inverse of LocalToMeshScale, so a round trip must return the original locals
		{
			INFO("MeshScaleRoundTrip");

			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FPoseValueBundleHeap LocalPose(SetA);
				MakeLocalPose(TransformType, LocalPose);

				FPoseValueBundleHeap RoundTripPose(SetA);
				Transformers::FBoneSpace::LocalToMeshScale(LocalPose, RoundTripPose);
				Transformers::FBoneSpace::MeshScaleToLocal(RoundTripPose, RoundTripPose);

				CHECK_MESSAGE("Round trip should return to local space",
					RoundTripPose.GetValueSpace().GetType() == EValueSpaceType::Local);

				CheckBoneScale(RoundTripPose, RootIndex, FVector(RootLocalScale), TEXT("Root should round trip"));
				CheckBoneScale(RoundTripPose, PelvisIndex, FVector(PelvisLocalScale), TEXT("Pelvis should round trip"));
				CheckBoneScale(RoundTripPose, SpineIndex, FVector(SpineLocalScale), TEXT("Spine should round trip"));
			}
		}

		// Mesh Rotation Space is the rotation analogue of Mesh Scale Space and already folds the root in.
		// It pins the convention the scale conversion is expected to match.
		{
			INFO("LocalToMeshRotation");

			FPoseValueBundleHeap LocalPose(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, LocalPose);

			FPoseValueBundleHeap MeshRotationPose(SetA);
			Transformers::FBoneSpace::LocalToMeshRotation(LocalPose, MeshRotationPose);

			CHECK_MESSAGE("Root should keep its own rotation",
				GetBoneRotation(MeshRotationPose, RootIndex).Equals(RootLocalRotation, BoneSpaceTolerance));

			CHECK_MESSAGE("Pelvis should fold in the root's rotation",
				GetBoneRotation(MeshRotationPose, PelvisIndex).Equals(RootLocalRotation * PelvisLocalRotation, BoneSpaceTolerance));

			CHECK_MESSAGE("Spine should fold in the whole ancestor chain",
				GetBoneRotation(MeshRotationPose, SpineIndex).Equals(RootLocalRotation * PelvisLocalRotation * SpineLocalRotation, BoneSpaceTolerance));
		}
	}
}
