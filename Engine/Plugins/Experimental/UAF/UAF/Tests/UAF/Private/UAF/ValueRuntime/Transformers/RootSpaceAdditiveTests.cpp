// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UAF/ValueRuntime/Transformers/AdditiveSpace.h"
#include "UAF/ValueRuntime/Transformers/BoneSpace.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	namespace
	{
		// Float32 bone transform formats compute in single precision while the expectations are built in double precision.
		constexpr float RootSpaceAdditiveTolerance = 1.0e-4f;

		enum class ETestAdditiveSpace : uint8
		{
			Mesh,
			Root,
		};
	}

	// A root space additive holds rotations relative to the root bone.
	// Applying it must give the same local transforms below the root whatever the root rotation of the base is, keeping the root itself is up to the anim ops.
	// Mesh space additives hold rotations relative to the component instead, so they skew as soon as the root rotates between creating and applying them.
	// That is the case root space exists for.
	TEST_CASE("UAF.ValueRuntime.Transformers.RootSpaceAdditive", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton.
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform::Identity);
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		const FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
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
		REQUIRE_MESSAGE("The root bone should be the first bone of the set", RootIndex.GetInt() == 0);

		const FValueTransformerMapPtr TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();

		const FQuat Yaw90(FVector::ZAxisVector, UE_HALF_PI);
		const FQuat Yaw30(FVector::ZAxisVector, UE_PI / 6.0);
		const FQuat Pitch20(FVector::YAxisVector, UE_PI / 9.0);
		const FQuat Roll15(FVector::XAxisVector, UE_PI / 12.0);

		// Base pose the additives are made from, the pelvis carries a translation so translation handling is exercised too.
		const FTransform PelvisLocal(FQuat(FVector::ZAxisVector, 0.3), FVector(0.0, 0.0, 90.0));
		const FTransform SpineLocal(FQuat(FVector::YAxisVector, 0.2), FVector(10.0, 0.0, 0.0));

		// A pitch on the pelvis and a roll on the spine, neither commutes with a root yaw.
		const FTransform PelvisSourceLocal(Pitch20 * PelvisLocal.GetRotation(), PelvisLocal.GetTranslation());
		const FTransform SpineSourceLocal(Roll15 * SpineLocal.GetRotation(), SpineLocal.GetTranslation());

		auto MakeLocalPose = [&SetA, RootIndex, PelvisIndex, SpineIndex](EBoneTransformType TransformType, const FTransform& Root, const FTransform& Pelvis, const FTransform& Spine, FPoseValueBundleHeap& OutPose)
			{
				OutPose.Reset(SetA);
				OutPose.SetValueSpace(FValueSpace(EValueSpaceType::Local));

				const FAttributeMappingKey BoneKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute>();
				TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = OutPose.GetBoundValueMaps().FindOrAdd<FBoneTransformAnimationAttribute>(BoneKey, TransformType);
				Bones->FillWithIdentity(false);

				Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ Root });
				Bones->SetValue(PelvisIndex, FBoneTransformAnimationAttribute{ Pelvis });
				Bones->SetValue(SpineIndex, FBoneTransformAnimationAttribute{ Spine });
			};

		// Mirrors the conversions of the make dynamic additive anim op.
		auto MakeAdditive = [&SetA, &TransformerMap](ETestAdditiveSpace Space, const FPoseValueBundle& Base, const FPoseValueBundle& Source, FPoseValueBundleHeap& OutAdditive)
			{
				FPoseValueBundleHeap ConvertedBase(SetA);
				FPoseValueBundleHeap ConvertedSource(SetA);
				if (Space == ETestAdditiveSpace::Root)
				{
					Transformers::FBoneSpace::LocalToRootRotation(Base, ConvertedBase);
					Transformers::FBoneSpace::LocalToRootRotation(Source, ConvertedSource);
				}
				else
				{
					Transformers::FBoneSpace::LocalToMeshRotation(Base, ConvertedBase);
					Transformers::FBoneSpace::LocalToMeshRotation(Source, ConvertedSource);
				}

				Transformers::FMakeAdditiveSpace::Apply(TransformerMap, ConvertedBase, ConvertedSource, OutAdditive);
			};

		// The transformer expects the base in the space of the additive, the conversion of a local base mirrors the apply anim ops.
		// The root bone is not checked here, keeping it is up to the anim ops.
		auto ApplyOntoLocalBase = [&TransformerMap](ETestAdditiveSpace Space, FPoseValueBundle& Target, const FPoseValueBundle& Additive, float Weight)
			{
				if (Space == ETestAdditiveSpace::Root)
				{
					Transformers::FBoneSpace::LocalToRootRotation(Target, Target);
					Transformers::FApplyAdditiveSpace::Apply(TransformerMap, Target, Additive, Weight, Target);
					Transformers::FBoneSpace::RootRotationToLocal(Target, Target);
				}
				else
				{
					Transformers::FBoneSpace::LocalToMeshRotation(Target, Target);
					Transformers::FApplyAdditiveSpace::Apply(TransformerMap, Target, Additive, Weight, Target);
					Transformers::FBoneSpace::MeshRotationToLocal(Target, Target);
				}
			};

		auto GetBone = [](const FPoseValueBundle& Pose, FAttributeSetIndex BoneIndex) -> FTransform
			{
				return Pose.FindBoneTransforms()->GetValue(BoneIndex).Value;
			};

		auto AreBonesEqual = [&GetBone](const FPoseValueBundle& PoseA, const FPoseValueBundle& PoseB, FAttributeSetIndex BoneIndex) -> bool
			{
				const FTransform A = GetBone(PoseA, BoneIndex);
				const FTransform B = GetBone(PoseB, BoneIndex);
				return A.GetRotation().Equals(B.GetRotation(), RootSpaceAdditiveTolerance)
					&& A.GetTranslation().Equals(B.GetTranslation(), RootSpaceAdditiveTolerance)
					&& A.GetScale3D().Equals(B.GetScale3D(), RootSpaceAdditiveTolerance);
			};

		// Root rotation space ignores the root, so bones below it must not depend on how the root is rotated.
		{
			INFO("LocalToRootRotation");

			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FPoseValueBundleHeap LocalPose(SetA);
				MakeLocalPose(TransformType, FTransform(Yaw90 * Pitch20), PelvisLocal, SpineLocal, LocalPose);

				FPoseValueBundleHeap RootRotationPose(SetA);
				Transformers::FBoneSpace::LocalToRootRotation(LocalPose, RootRotationPose);

				CHECK_MESSAGE("Output should be flagged as root rotation space only",
					RootRotationPose.GetValueSpace().GetMixedSpaceFlags() == EMixedSpaceFlags::RootRotation);
				CHECK_MESSAGE("Root should keep its own local transform",
					GetBone(RootRotationPose, RootIndex).GetRotation().Equals(Yaw90 * Pitch20, RootSpaceAdditiveTolerance));
				CHECK_MESSAGE("Pelvis should ignore the root rotation",
					GetBone(RootRotationPose, PelvisIndex).GetRotation().Equals(PelvisLocal.GetRotation(), RootSpaceAdditiveTolerance));
				CHECK_MESSAGE("Spine should fold in its ancestors below the root",
					GetBone(RootRotationPose, SpineIndex).GetRotation().Equals(PelvisLocal.GetRotation() * SpineLocal.GetRotation(), RootSpaceAdditiveTolerance));

				FPoseValueBundleHeap UnrotatedRootPose(SetA);
				MakeLocalPose(TransformType, FTransform::Identity, PelvisLocal, SpineLocal, UnrotatedRootPose);
				Transformers::FBoneSpace::LocalToRootRotation(UnrotatedRootPose, UnrotatedRootPose);
				CHECK_MESSAGE("Pelvis in root space should not depend on the root rotation", AreBonesEqual(RootRotationPose, UnrotatedRootPose, PelvisIndex));
				CHECK_MESSAGE("Spine in root space should not depend on the root rotation", AreBonesEqual(RootRotationPose, UnrotatedRootPose, SpineIndex));

				Transformers::FBoneSpace::RootRotationToLocal(RootRotationPose, RootRotationPose);
				CHECK_MESSAGE("Round trip should return to local space", RootRotationPose.GetValueSpace().GetType() == EValueSpaceType::Local);
				CHECK_MESSAGE("Root should round trip", AreBonesEqual(RootRotationPose, LocalPose, RootIndex));
				CHECK_MESSAGE("Pelvis should round trip", AreBonesEqual(RootRotationPose, LocalPose, PelvisIndex));
				CHECK_MESSAGE("Spine should round trip", AreBonesEqual(RootRotationPose, LocalPose, SpineIndex));
			}
		}

		{
			INFO("MakeOutputSpace");

			FPoseValueBundleHeap Base(SetA);
			FPoseValueBundleHeap Source(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, Base);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisSourceLocal, SpineSourceLocal, Source);

			FPoseValueBundleHeap Additive(SetA);
			MakeAdditive(ETestAdditiveSpace::Root, Base, Source, Additive);

			CHECK_MESSAGE("Additive should be an additive in root rotation space", Additive.GetValueSpace() == FValueSpace(EMixedSpaceFlags::RootRotation, true));
		}

		// The additive is made once, then applied onto a base with an unrotated root and onto the same base with a rotated (yawed and tilted) root.
		// Root space must produce identical locals below the root, mesh space must not.
		{
			INFO("ApplyIndependentOfBaseRoot");

			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				// The source root differs from the base root so the additive holds a root delta the apply side has to discard.
				FPoseValueBundleHeap Base(SetA);
				FPoseValueBundleHeap Source(SetA);
				MakeLocalPose(TransformType, FTransform::Identity, PelvisLocal, SpineLocal, Base);
				MakeLocalPose(TransformType, FTransform(Yaw30), PelvisSourceLocal, SpineSourceLocal, Source);

				const FTransform RotatedRoot(Yaw90 * Pitch20, FVector(5.0, 0.0, 0.0));

				for (ETestAdditiveSpace Space : { ETestAdditiveSpace::Root, ETestAdditiveSpace::Mesh })
				{
					INFO("Space=" << (Space == ETestAdditiveSpace::Root ? "Root" : "Mesh"));

					FPoseValueBundleHeap Additive(SetA);
					MakeAdditive(Space, Base, Source, Additive);

					for (float Weight : { 1.0f, 0.5f })
					{
						INFO("Weight=" << Weight);

						FPoseValueBundleHeap UnrotatedTarget(SetA);
						FPoseValueBundleHeap RotatedTarget(SetA);
						MakeLocalPose(TransformType, FTransform::Identity, PelvisLocal, SpineLocal, UnrotatedTarget);
						MakeLocalPose(TransformType, RotatedRoot, PelvisLocal, SpineLocal, RotatedTarget);

						ApplyOntoLocalBase(Space, UnrotatedTarget, Additive, Weight);
						ApplyOntoLocalBase(Space, RotatedTarget, Additive, Weight);

						if (Space == ETestAdditiveSpace::Root)
						{
							CHECK_MESSAGE("Pelvis should not depend on the base root", AreBonesEqual(UnrotatedTarget, RotatedTarget, PelvisIndex));
							CHECK_MESSAGE("Spine should not depend on the base root", AreBonesEqual(UnrotatedTarget, RotatedTarget, SpineIndex));
						}
						else
						{
							CHECK_MESSAGE("Mesh space pelvis is expected to skew with the base root", !AreBonesEqual(UnrotatedTarget, RotatedTarget, PelvisIndex));
						}
					}
				}
			}
		}

		// The roots the additive is made from must not leak into the delta below the root, whether they match or differ.
		{
			INFO("IndependentOfCreationRoots");

			FPoseValueBundleHeap Base(SetA);
			FPoseValueBundleHeap Source(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, Base);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisSourceLocal, SpineSourceLocal, Source);

			FPoseValueBundleHeap SharedRotatedRootBase(SetA);
			FPoseValueBundleHeap SharedRotatedRootSource(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform(Yaw90), PelvisLocal, SpineLocal, SharedRotatedRootBase);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform(Yaw90), PelvisSourceLocal, SpineSourceLocal, SharedRotatedRootSource);

			FPoseValueBundleHeap MismatchedRootSource(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform(Yaw30), PelvisSourceLocal, SpineSourceLocal, MismatchedRootSource);

			for (ETestAdditiveSpace Space : { ETestAdditiveSpace::Root, ETestAdditiveSpace::Mesh })
			{
				INFO("Space=" << (Space == ETestAdditiveSpace::Root ? "Root" : "Mesh"));

				FPoseValueBundleHeap Reference(SetA);
				FPoseValueBundleHeap SharedRotatedRoot(SetA);
				FPoseValueBundleHeap MismatchedRoot(SetA);
				MakeAdditive(Space, Base, Source, Reference);
				MakeAdditive(Space, SharedRotatedRootBase, SharedRotatedRootSource, SharedRotatedRoot);
				MakeAdditive(Space, Base, MismatchedRootSource, MismatchedRoot);

				if (Space == ETestAdditiveSpace::Root)
				{
					CHECK_MESSAGE("A shared rotated root should not change the pelvis delta", AreBonesEqual(Reference, SharedRotatedRoot, PelvisIndex));
					CHECK_MESSAGE("A shared rotated root should not change the spine delta", AreBonesEqual(Reference, SharedRotatedRoot, SpineIndex));
					CHECK_MESSAGE("Mismatched roots should not change the pelvis delta", AreBonesEqual(Reference, MismatchedRoot, PelvisIndex));
					CHECK_MESSAGE("Mismatched roots should not change the spine delta", AreBonesEqual(Reference, MismatchedRoot, SpineIndex));
				}
				else
				{
					CHECK_MESSAGE("Mesh space bakes a shared rotated root into the pelvis delta", !AreBonesEqual(Reference, SharedRotatedRoot, PelvisIndex));
					CHECK_MESSAGE("Mesh space bakes mismatched roots into the pelvis delta", !AreBonesEqual(Reference, MismatchedRoot, PelvisIndex));
				}
			}
		}

		// With identity roots everywhere, root space and mesh space are the same space, so both must give the same result.
		{
			INFO("MatchesMeshSpaceWithIdentityRoots");

			FPoseValueBundleHeap Base(SetA);
			FPoseValueBundleHeap Source(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, Base);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisSourceLocal, SpineSourceLocal, Source);

			FPoseValueBundleHeap RootAdditive(SetA);
			FPoseValueBundleHeap MeshAdditive(SetA);
			MakeAdditive(ETestAdditiveSpace::Root, Base, Source, RootAdditive);
			MakeAdditive(ETestAdditiveSpace::Mesh, Base, Source, MeshAdditive);

			for (float Weight : { 1.0f, 0.5f })
			{
				INFO("Weight=" << Weight);

				FPoseValueBundleHeap RootTarget(SetA);
				FPoseValueBundleHeap MeshTarget(SetA);
				MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, RootTarget);
				MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, MeshTarget);

				ApplyOntoLocalBase(ETestAdditiveSpace::Root, RootTarget, RootAdditive, Weight);
				ApplyOntoLocalBase(ETestAdditiveSpace::Mesh, MeshTarget, MeshAdditive, Weight);

				CHECK_MESSAGE("Pelvis should match mesh space", AreBonesEqual(RootTarget, MeshTarget, PelvisIndex));
				CHECK_MESSAGE("Spine should match mesh space", AreBonesEqual(RootTarget, MeshTarget, SpineIndex));
			}

			// At full weight the source pose is reconstructed exactly.
			FPoseValueBundleHeap Target(SetA);
			MakeLocalPose(EBoneTransformType::VQVd, FTransform::Identity, PelvisLocal, SpineLocal, Target);
			ApplyOntoLocalBase(ETestAdditiveSpace::Root, Target, RootAdditive, 1.0f);
			CHECK_MESSAGE("Pelvis should reconstruct the source", AreBonesEqual(Target, Source, PelvisIndex));
			CHECK_MESSAGE("Spine should reconstruct the source", AreBonesEqual(Target, Source, SpineIndex));
		}
	}
}
