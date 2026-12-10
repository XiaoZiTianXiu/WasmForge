// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "BoneIndices.h"
#include "Transformers/TransformerTestUtil.h"
#include "ReferenceSkeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "ReferencePose.h"
#include "LODPose.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	// Builds a minimal FReferencePose with a 1:1 LOD/Skeleton/Mesh bone mapping.
	// All bones live in a single LOD level. The first entry in BoneNames is the root.
	static void BuildSimpleReferencePose(USkeleton* Skeleton, const TArray<FName>& BoneNames, FReferencePose& OutRefPose)
	{
		const int32 NumBones = BoneNames.Num();

		TArray<FBoneIndexType> ParentMap;
		ParentMap.SetNum(NumBones);
		ParentMap[0] = INVALID_BONE_INDEX;
		for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
		{
			ParentMap[BoneIndex] = 0; // All non-root bones parented to root
		}

		TArray<FBoneIndexType> IdentityMap;
		IdentityMap.SetNum(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			IdentityMap[BoneIndex] = static_cast<FBoneIndexType>(BoneIndex);
		}

		const TArray<TArray<FBoneIndexType>> ParentMapPerLOD = { ParentMap };
		const TArray<TArray<FBoneIndexType>> MeshMapPerLOD = { IdentityMap };
		const TArray<TArray<FBoneIndexType>> SkeletonMapPerLOD = { IdentityMap };

		TArray<int32> LODNumBones;
		LODNumBones.Add(NumBones);

		TMap<FName, FBoneIndexType> NameToLODBoneIndexMap;
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			NameToLODBoneIndexMap.Add(BoneNames[BoneIndex], static_cast<FBoneIndexType>(BoneIndex));
		}

		UE::Anim::FBulkCurveFlags CurveFlags;

		OutRefPose.Initialize(
			Skeleton->GetReferenceSkeleton(),
			ParentMapPerLOD,
			MeshMapPerLOD,
			SkeletonMapPerLOD,
			IdentityMap,
			IdentityMap,
			LODNumBones,
			NameToLODBoneIndexMap,
			CurveFlags,
			/*bFastPath=*/true);

		OutRefPose.Skeleton = Skeleton;
	}

	// =========================================================================
	// ConvertCurves
	// =========================================================================

	TEST_CASE("UAF.ValueRuntime.InteropUtils.ConvertCurves", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

		// Set A contains "BoundCurve" as a bound float attribute.
		// "UnboundCurve" is intentionally not bound to any set.
		SetBinding->AddAttributeToSet(TEXT("BoundCurve"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet(TEXT("SetA"));

		const float BoundValue = 0.5f;
		const float UnboundValue = 1.25f;

		// ----- FBlendedHeapCurve -> FPoseValueBundle -----
		{
			INFO("FBlendedHeapCurve -> FPoseValueBundle");

			FBlendedHeapCurve InputCurves;
			InputCurves.Add(TEXT("BoundCurve"), BoundValue);
			InputCurves.Add(TEXT("UnboundCurve"), UnboundValue);

			FPoseValueBundleHeap OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertCurves(InputCurves, OutputBundle);

			// Bound curve should land in the bound float map.
			if (TBoundValueMap<FFloatAnimationAttribute>* BoundFloats = OutputBundle.FindFloatCurves())
			{
				const FAttributeSetIndex Index = BoundFloats->GetTypedSet().FindIndex(FName(TEXT("BoundCurve")));
				CHECK_MESSAGE("Bound curve index resolves", Index.IsValid());
				if (Index.IsValid())
				{
					CHECK_MESSAGE("Bound curve value matches", BoundFloats->GetValue(Index).Value == BoundValue);
				}
			}
			else
			{
				FAIL_CHECK("Output bundle should have a bound float curve map");
			}

			// Unbound curve should land in the unbound float map.
			const TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = OutputBundle.GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
			CHECK_MESSAGE("Unbound float map exists", UnboundFloats != nullptr);
			if (UnboundFloats != nullptr)
			{
				const FFloatAnimationAttribute* Found = UnboundFloats->Find(FName(TEXT("UnboundCurve")));
				CHECK_MESSAGE("Unbound curve found", Found != nullptr);
				if (Found != nullptr)
				{
					CHECK_MESSAGE("Unbound curve value matches", Found->Value == UnboundValue);
				}
			}
		}

		// ----- FBlendedCurve -> FPoseValueBundle -----
		{
			INFO("FBlendedCurve -> FPoseValueBundle");

			FMemMark MemMark(FMemStack::Get());
			FBlendedCurve InputCurves;
			InputCurves.Add(TEXT("BoundCurve"), BoundValue);
			InputCurves.Add(TEXT("UnboundCurve"), UnboundValue);

			FPoseValueBundleStack OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertCurves(InputCurves, OutputBundle);

			// Bound curve should land in the bound float map.
			if (TBoundValueMap<FFloatAnimationAttribute>* BoundFloats = OutputBundle.FindFloatCurves())
			{
				const FAttributeSetIndex Index = BoundFloats->GetTypedSet().FindIndex(FName(TEXT("BoundCurve")));
				CHECK_MESSAGE("Bound curve index resolves", Index.IsValid());
				if (Index.IsValid())
				{
					CHECK_MESSAGE("Bound curve value matches", BoundFloats->GetValue(Index).Value == BoundValue);
				}
			}
			else
			{
				FAIL_CHECK("Output bundle should have a bound float curve map");
			}

			// Unbound curve should land in the unbound float map.
			const TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = OutputBundle.GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
			CHECK_MESSAGE("Unbound float map exists", UnboundFloats != nullptr);
			if (UnboundFloats != nullptr)
			{
				const FFloatAnimationAttribute* Found = UnboundFloats->Find(FName(TEXT("UnboundCurve")));
				CHECK_MESSAGE("Unbound curve found", Found != nullptr);
				if (Found != nullptr)
				{
					CHECK_MESSAGE("Unbound curve value matches", Found->Value == UnboundValue);
				}
			}
		}

		// ----- FPoseValueBundle -> FBlendedHeapCurve -----
		{
			INFO("FPoseValueBundle -> FBlendedHeapCurve");

			FPoseValueBundleHeap InputBundle(SetA);

			TBoundValueMap<FFloatAnimationAttribute>* BoundFloats = InputBundle.GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>());
			const FAttributeSetIndex BoundIndex = BoundFloats->GetTypedSet().FindIndex(FName(TEXT("BoundCurve")));
			BoundFloats->SetValue(BoundIndex, FFloatAnimationAttribute{ BoundValue });

			TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = InputBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
			UnboundFloats->Add(FName(TEXT("UnboundCurve")), FFloatAnimationAttribute{ UnboundValue });

			FBlendedHeapCurve OutputCurves;
			ConvertCurves(InputBundle, OutputCurves);

			bool bHasBound = false;
			const float OutBound = OutputCurves.Get(FName(TEXT("BoundCurve")), bHasBound);
			CHECK_MESSAGE("Bound curve present in output", bHasBound);
			CHECK_MESSAGE("Bound curve value preserved", OutBound == BoundValue);

			bool bHasUnbound = false;
			const float OutUnbound = OutputCurves.Get(FName(TEXT("UnboundCurve")), bHasUnbound);
			CHECK_MESSAGE("Unbound curve present in output", bHasUnbound);
			CHECK_MESSAGE("Unbound curve value preserved", OutUnbound == UnboundValue);
		}

		// ----- FPoseValueBundle -> FBlendedCurve -----
		{
			INFO("FPoseValueBundle -> FBlendedCurve");

			FMemMark MemMark(FMemStack::Get());

			FPoseValueBundleStack InputBundle(SetA);

			TBoundValueMap<FFloatAnimationAttribute>* BoundFloats = InputBundle.GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>());
			const FAttributeSetIndex BoundIndex = BoundFloats->GetTypedSet().FindIndex(FName(TEXT("BoundCurve")));
			BoundFloats->SetValue(BoundIndex, FFloatAnimationAttribute{ BoundValue });

			TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = InputBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
			UnboundFloats->Add(FName(TEXT("UnboundCurve")), FFloatAnimationAttribute{ UnboundValue });

			FBlendedCurve OutputCurves;
			ConvertCurves(InputBundle, OutputCurves);

			bool bHasBound = false;
			const float OutBound = OutputCurves.Get(FName(TEXT("BoundCurve")), bHasBound);
			CHECK_MESSAGE("Bound curve present in output", bHasBound);
			CHECK_MESSAGE("Bound curve value preserved", OutBound == BoundValue);

			bool bHasUnbound = false;
			const float OutUnbound = OutputCurves.Get(FName(TEXT("UnboundCurve")), bHasUnbound);
			CHECK_MESSAGE("Unbound curve present in output", bHasUnbound);
			CHECK_MESSAGE("Unbound curve value preserved", OutUnbound == UnboundValue);
		}
	}

	// =========================================================================
	// ConvertAttributes
	// =========================================================================

	TEST_CASE("UAF.ValueRuntime.InteropUtils.ConvertAttributes", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

		// Bind a vector attribute named "BoundVec" to SetA. "UnboundVec" is left unbound.
		SetBinding->AddAttributeToSet(TEXT("BoundVec"), FVectorAnimationAttribute::StaticStruct(), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet(TEXT("SetA"));

		const FVector BoundVecValue(1.0, 2.0, 3.0);
		const FVector UnboundVecValue(10.0, 20.0, 30.0);

		const FCompactPoseBoneIndex RootBoneIndex(0);

		// ----- FStackAttributeContainer -> FPoseValueBundle -----
		{
			INFO("FStackAttributeContainer -> FPoseValueBundle");

			FMemMark MemMark(FMemStack::Get());

			Anim::FStackAttributeContainer InputAttributes;
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex), BoundAttr);

			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex), UnboundAttr);

			FPoseValueBundleStack OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertAttributes(InputAttributes, OutputBundle);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = OutputBundle.GetBoundValueMaps().Find<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			CHECK_MESSAGE("Bound vec map exists", BoundVecs != nullptr);
			if (BoundVecs != nullptr)
			{
				const FAttributeSetIndex Index = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
				CHECK_MESSAGE("Bound vec index valid", Index.IsValid());
				if (Index.IsValid())
				{
					CHECK_MESSAGE("Bound vec value matches", BoundVecs->GetValue(Index).Value.Equals(BoundVecValue));
				}
			}

			const TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = OutputBundle.GetUnboundValueMaps().Find<FVectorAnimationAttribute>();
			CHECK_MESSAGE("Unbound vec map exists", UnboundVecs != nullptr);
			if (UnboundVecs != nullptr)
			{
				const FVectorAnimationAttribute* Found = UnboundVecs->Find(FName(TEXT("UnboundVec")));
				CHECK_MESSAGE("Unbound vec found", Found != nullptr);
				if (Found != nullptr)
				{
					CHECK_MESSAGE("Unbound vec value matches", Found->Value.Equals(UnboundVecValue));
				}
			}
		}

		// ----- FHeapAttributeContainer -> FPoseValueBundle -----
		{
			INFO("FHeapAttributeContainer -> FPoseValueBundle");

			Anim::FHeapAttributeContainer InputAttributes;
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex), BoundAttr);

			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex), UnboundAttr);

			FPoseValueBundleHeap OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertAttributes(InputAttributes, OutputBundle);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = OutputBundle.GetBoundValueMaps().Find<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			CHECK_MESSAGE("Bound vec map exists", BoundVecs != nullptr);
			if (BoundVecs != nullptr)
			{
				const FAttributeSetIndex Index = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
				CHECK_MESSAGE("Bound vec index valid", Index.IsValid());
				if (Index.IsValid())
				{
					CHECK_MESSAGE("Bound vec value matches", BoundVecs->GetValue(Index).Value.Equals(BoundVecValue));
				}
			}

			const TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = OutputBundle.GetUnboundValueMaps().Find<FVectorAnimationAttribute>();
			CHECK_MESSAGE("Unbound vec map exists", UnboundVecs != nullptr);
			if (UnboundVecs != nullptr)
			{
				const FVectorAnimationAttribute* Found = UnboundVecs->Find(FName(TEXT("UnboundVec")));
				CHECK_MESSAGE("Unbound vec found", Found != nullptr);
				if (Found != nullptr)
				{
					CHECK_MESSAGE("Unbound vec value matches", Found->Value.Equals(UnboundVecValue));
				}
			}
		}

		// ----- FMeshAttributeContainer -> FPoseValueBundle -----
		{
			INFO("FMeshAttributeContainer -> FPoseValueBundle");

			Anim::FMeshAttributeContainer InputAttributes;
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex), BoundAttr);

			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			InputAttributes.Add<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex), UnboundAttr);

			FPoseValueBundleHeap OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertAttributes(InputAttributes, OutputBundle);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = OutputBundle.GetBoundValueMaps().Find<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			CHECK_MESSAGE("Bound vec map exists", BoundVecs != nullptr);
			if (BoundVecs != nullptr)
			{
				const FAttributeSetIndex Index = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
				CHECK_MESSAGE("Bound vec index valid", Index.IsValid());
				if (Index.IsValid())
				{
					CHECK_MESSAGE("Bound vec value matches", BoundVecs->GetValue(Index).Value.Equals(BoundVecValue));
				}
			}

			const TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = OutputBundle.GetUnboundValueMaps().Find<FVectorAnimationAttribute>();
			CHECK_MESSAGE("Unbound vec map exists", UnboundVecs != nullptr);
			if (UnboundVecs != nullptr)
			{
				const FVectorAnimationAttribute* Found = UnboundVecs->Find(FName(TEXT("UnboundVec")));
				CHECK_MESSAGE("Unbound vec found", Found != nullptr);
				if (Found != nullptr)
				{
					CHECK_MESSAGE("Unbound vec value matches", Found->Value.Equals(UnboundVecValue));
				}
			}
		}

		// ----- FPoseValueBundle -> FStackAttributeContainer -----
		{
			INFO("FPoseValueBundle -> FStackAttributeContainer");

			FMemMark MemMark(FMemStack::Get());

			FPoseValueBundleStack InputBundle(SetA);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = InputBundle.GetBoundValueMaps().FindOrAdd<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			const FAttributeSetIndex BoundIndex = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			BoundVecs->SetValue(BoundIndex, BoundAttr);

			TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = InputBundle.GetUnboundValueMaps().FindOrAdd<FVectorAnimationAttribute>();
			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			UnboundVecs->Add(FName(TEXT("UnboundVec")), UnboundAttr);

			Anim::FStackAttributeContainer OutputAttributes;
			ConvertAttributes(InputBundle, OutputAttributes);

			const FVectorAnimationAttribute* OutBound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex));
			CHECK_MESSAGE("Bound vec made it to output", OutBound != nullptr);
			if (OutBound != nullptr)
			{
				CHECK_MESSAGE("Bound vec value preserved", OutBound->Value.Equals(BoundVecValue));
			}

			const FVectorAnimationAttribute* OutUnbound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex));
			CHECK_MESSAGE("Unbound vec made it to output", OutUnbound != nullptr);
			if (OutUnbound != nullptr)
			{
				CHECK_MESSAGE("Unbound vec value preserved", OutUnbound->Value.Equals(UnboundVecValue));
			}
		}

		// ----- FPoseValueBundle -> FHeapAttributeContainer -----
		{
			INFO("FPoseValueBundle -> FHeapAttributeContainer");

			FPoseValueBundleHeap InputBundle(SetA);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = InputBundle.GetBoundValueMaps().FindOrAdd<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			const FAttributeSetIndex BoundIndex = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			BoundVecs->SetValue(BoundIndex, BoundAttr);

			TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = InputBundle.GetUnboundValueMaps().FindOrAdd<FVectorAnimationAttribute>();
			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			UnboundVecs->Add(FName(TEXT("UnboundVec")), UnboundAttr);

			Anim::FHeapAttributeContainer OutputAttributes;
			ConvertAttributes(InputBundle, OutputAttributes);

			const FVectorAnimationAttribute* OutBound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex));
			CHECK_MESSAGE("Bound vec made it to output", OutBound != nullptr);
			if (OutBound != nullptr)
			{
				CHECK_MESSAGE("Bound vec value preserved", OutBound->Value.Equals(BoundVecValue));
			}

			const FVectorAnimationAttribute* OutUnbound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex));
			CHECK_MESSAGE("Unbound vec made it to output", OutUnbound != nullptr);
			if (OutUnbound != nullptr)
			{
				CHECK_MESSAGE("Unbound vec value preserved", OutUnbound->Value.Equals(UnboundVecValue));
			}
		}

		// ----- FPoseValueBundle -> FMeshAttributeContainer -----
		{
			INFO("FPoseValueBundle -> FMeshAttributeContainer");

			FPoseValueBundleHeap InputBundle(SetA);

			TBoundValueMap<FVectorAnimationAttribute>* BoundVecs = InputBundle.GetBoundValueMaps().FindOrAdd<FVectorAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FVectorAnimationAttribute>());
			const FAttributeSetIndex BoundIndex = BoundVecs->GetTypedSet().FindIndex(FName(TEXT("BoundVec")));
			FVectorAnimationAttribute BoundAttr;
			BoundAttr.Value = BoundVecValue;
			BoundVecs->SetValue(BoundIndex, BoundAttr);

			TUnboundValueMap<FVectorAnimationAttribute>* UnboundVecs = InputBundle.GetUnboundValueMaps().FindOrAdd<FVectorAnimationAttribute>();
			FVectorAnimationAttribute UnboundAttr;
			UnboundAttr.Value = UnboundVecValue;
			UnboundVecs->Add(FName(TEXT("UnboundVec")), UnboundAttr);

			Anim::FMeshAttributeContainer OutputAttributes;
			ConvertAttributes(InputBundle, OutputAttributes);

			const FVectorAnimationAttribute* OutBound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("BoundVec")), RootBoneIndex));
			CHECK_MESSAGE("Bound vec made it to output", OutBound != nullptr);
			if (OutBound != nullptr)
			{
				CHECK_MESSAGE("Bound vec value preserved", OutBound->Value.Equals(BoundVecValue));
			}

			const FVectorAnimationAttribute* OutUnbound = OutputAttributes.Find<FVectorAnimationAttribute>(Anim::FAttributeId(FName(TEXT("UnboundVec")), RootBoneIndex));
			CHECK_MESSAGE("Unbound vec made it to output", OutUnbound != nullptr);
			if (OutUnbound != nullptr)
			{
				CHECK_MESSAGE("Unbound vec value preserved", OutUnbound->Value.Equals(UnboundVecValue));
			}
		}
	}

	// =========================================================================
	// ConvertBones
	// =========================================================================

	TEST_CASE("UAF.ValueRuntime.InteropUtils.ConvertBones", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		// Build a binding with a 3-bone skeleton: Root, ChildA, ChildB.
		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("ChildA"), TEXT("ChildA"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("ChildB"), TEXT("ChildB"), 0), FTransform::Identity);
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());
		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));

		// Bind Root and ChildA to SetA. ChildB is intentionally unbound to verify pose fall-back to ref pose.
		SetBinding->AddBoneToSet(TEXT("Root"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("ChildA"), SetAGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet(TEXT("SetA"));

		// Build a minimal reference pose covering the three bones at LOD 0.
		USkeleton* Skeleton = const_cast<USkeleton*>(SetBinding->GetSkeleton().Get());
		FReferencePose RefPose;
		BuildSimpleReferencePose(Skeleton, { TEXT("Root"), TEXT("ChildA"), TEXT("ChildB") }, RefPose);

		const FTransform RootTransform(FQuat::Identity, FVector(1.0, 0.0, 0.0));
		const FTransform ChildATransform(FQuat::Identity, FVector(0.0, 2.0, 0.0));
		const FTransform ChildBTransform(FQuat::Identity, FVector(0.0, 0.0, 3.0));

		// ----- FLODPoseHeap -> FPoseValueBundle -----
		{
			INFO("FLODPoseHeap -> FPoseValueBundle");

			FLODPoseHeap InputPose(RefPose, /*LODLevel=*/0, /*bSetRefPose=*/false, /*bAdditive=*/false);
			InputPose.LocalTransformsView[0] = RootTransform;
			InputPose.LocalTransformsView[1] = ChildATransform;
			InputPose.LocalTransformsView[2] = ChildBTransform;

			FPoseValueBundleHeap OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertBones(InputPose, OutputBundle);

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = OutputBundle.FindBoneTransforms();
			CHECK_MESSAGE("Bone transforms map exists", BoneTransforms != nullptr);
			if (BoneTransforms != nullptr)
			{
				const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();

				const FAttributeSetIndex RootIndex = TypedSet.FindIndex(FName(TEXT("Root")));
				CHECK_MESSAGE("Root index valid", RootIndex.IsValid());
				if (RootIndex.IsValid())
				{
					CHECK_MESSAGE("Root transform copied", BoneTransforms->GetValue(RootIndex).Value.Equals(RootTransform));
				}

				const FAttributeSetIndex ChildAIndex = TypedSet.FindIndex(FName(TEXT("ChildA")));
				CHECK_MESSAGE("ChildA index valid", ChildAIndex.IsValid());
				if (ChildAIndex.IsValid())
				{
					CHECK_MESSAGE("ChildA transform copied", BoneTransforms->GetValue(ChildAIndex).Value.Equals(ChildATransform));
				}

				// ChildB was not bound to the set, so it should not appear.
				const FAttributeSetIndex ChildBIndex = TypedSet.FindIndex(FName(TEXT("ChildB")));
				CHECK_MESSAGE("ChildB is not bound to SetA", !ChildBIndex.IsValid());
			}
		}

		// ----- FLODPoseStack -> FPoseValueBundle -----
		{
			INFO("FLODPoseStack -> FPoseValueBundle");

			FMemMark MemMark(FMemStack::Get());

			FLODPoseStack InputPose(RefPose, /*LODLevel=*/0, /*bSetRefPose=*/false, /*bAdditive=*/false);
			InputPose.LocalTransformsView[0] = RootTransform;
			InputPose.LocalTransformsView[1] = ChildATransform;
			InputPose.LocalTransformsView[2] = ChildBTransform;

			FPoseValueBundleStack OutputBundle(SetA);
			OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			ConvertBones(InputPose, OutputBundle);

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = OutputBundle.FindBoneTransforms();
			CHECK_MESSAGE("Bone transforms map exists", BoneTransforms != nullptr);
			if (BoneTransforms != nullptr)
			{
				const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();

				const FAttributeSetIndex RootIndex = TypedSet.FindIndex(FName(TEXT("Root")));
				CHECK_MESSAGE("Root index valid", RootIndex.IsValid());
				if (RootIndex.IsValid())
				{
					CHECK_MESSAGE("Root transform copied", BoneTransforms->GetValue(RootIndex).Value.Equals(RootTransform));
				}

				const FAttributeSetIndex ChildAIndex = TypedSet.FindIndex(FName(TEXT("ChildA")));
				CHECK_MESSAGE("ChildA index valid", ChildAIndex.IsValid());
				if (ChildAIndex.IsValid())
				{
					CHECK_MESSAGE("ChildA transform copied", BoneTransforms->GetValue(ChildAIndex).Value.Equals(ChildATransform));
				}

				// ChildB was not bound to the set, so it should not appear.
				const FAttributeSetIndex ChildBIndex = TypedSet.FindIndex(FName(TEXT("ChildB")));
				CHECK_MESSAGE("ChildB is not bound to SetA", !ChildBIndex.IsValid());
			}
		}

		// ----- FPoseValueBundle -> FLODPoseHeap -----
		{
			INFO("FPoseValueBundle -> FLODPoseHeap");

			FPoseValueBundleHeap InputBundle(SetA);
			InputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = InputBundle.FindBoneTransforms();
			CHECK_MESSAGE("Input bundle has bone transforms", BoneTransforms != nullptr);
			if (BoneTransforms == nullptr)
			{
				return;
			}

			const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();
			const FAttributeSetIndex RootIndex = TypedSet.FindIndex(FName(TEXT("Root")));
			const FAttributeSetIndex ChildAIndex = TypedSet.FindIndex(FName(TEXT("ChildA")));

			FBoneTransformAnimationAttribute RootAttr; RootAttr.Value = RootTransform;
			FBoneTransformAnimationAttribute ChildAAttr; ChildAAttr.Value = ChildATransform;
			BoneTransforms->SetValue(RootIndex, RootAttr);
			BoneTransforms->SetValue(ChildAIndex, ChildAAttr);

			// Pre-fill the LOD pose with sentinel values to verify Root/ChildA get overwritten and ChildB
			// falls back to ref-pose (because it is not bound in SetA).
			FLODPoseHeap OutputPose(RefPose, /*LODLevel=*/0, /*bSetRefPose=*/false, /*bAdditive=*/false);
			const FTransform Sentinel(FQuat::Identity, FVector(99.0, 99.0, 99.0));
			OutputPose.LocalTransformsView[0] = Sentinel;
			OutputPose.LocalTransformsView[1] = Sentinel;
			OutputPose.LocalTransformsView[2] = Sentinel;

			ConvertBones(InputBundle, OutputPose);

			CHECK_MESSAGE("Root transform restored", ((FTransform)OutputPose.LocalTransformsView[0]).Equals(RootTransform));
			CHECK_MESSAGE("ChildA transform restored", ((FTransform)OutputPose.LocalTransformsView[1]).Equals(ChildATransform));
			// ChildB is unbound, should fall back to its ref-pose transform (identity here).
			CHECK_MESSAGE("ChildB falls back to ref pose", ((FTransform)OutputPose.LocalTransformsView[2]).Equals(FTransform::Identity));
		}

		// ----- FPoseValueBundle -> FLODPoseStack -----
		{
			INFO("FPoseValueBundle -> FLODPoseStack");

			FMemMark MemMark(FMemStack::Get());

			FPoseValueBundleStack InputBundle(SetA);
			InputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = InputBundle.FindBoneTransforms();
			CHECK_MESSAGE("Input bundle has bone transforms", BoneTransforms != nullptr);
			if (BoneTransforms == nullptr)
			{
				return;
			}

			const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();
			const FAttributeSetIndex RootIndex = TypedSet.FindIndex(FName(TEXT("Root")));
			const FAttributeSetIndex ChildAIndex = TypedSet.FindIndex(FName(TEXT("ChildA")));

			FBoneTransformAnimationAttribute RootAttr; RootAttr.Value = RootTransform;
			FBoneTransformAnimationAttribute ChildAAttr; ChildAAttr.Value = ChildATransform;
			BoneTransforms->SetValue(RootIndex, RootAttr);
			BoneTransforms->SetValue(ChildAIndex, ChildAAttr);

			// Pre-fill the LOD pose with sentinel values to verify Root/ChildA get overwritten and ChildB
			// falls back to ref-pose (because it is not bound in SetA).
			FLODPoseStack OutputPose(RefPose, /*LODLevel=*/0, /*bSetRefPose=*/false, /*bAdditive=*/false);
			const FTransform Sentinel(FQuat::Identity, FVector(99.0, 99.0, 99.0));
			OutputPose.LocalTransformsView[0] = Sentinel;
			OutputPose.LocalTransformsView[1] = Sentinel;
			OutputPose.LocalTransformsView[2] = Sentinel;

			ConvertBones(InputBundle, OutputPose);

			CHECK_MESSAGE("Root transform restored", ((FTransform)OutputPose.LocalTransformsView[0]).Equals(RootTransform));
			CHECK_MESSAGE("ChildA transform restored", ((FTransform)OutputPose.LocalTransformsView[1]).Equals(ChildATransform));
			// ChildB is unbound, should fall back to its ref-pose transform (identity here).
			CHECK_MESSAGE("ChildB falls back to ref pose", ((FTransform)OutputPose.LocalTransformsView[2]).Equals(FTransform::Identity));
		}
	}
}
