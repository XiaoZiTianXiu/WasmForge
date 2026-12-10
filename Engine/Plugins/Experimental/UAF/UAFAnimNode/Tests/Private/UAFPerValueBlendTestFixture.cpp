// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFPerValueBlendTestFixture.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Containers/Map.h"
#include "HierarchyTableDefaultTypes.h"
#include "MaskProfile/HierarchyTableTypeMask.h"
#include "ReferenceSkeleton.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/AttributeMappingKey.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	void FUAFBlendProfileTests::InitFromTable(TNotNull<UUAFBlendProfile*> BlendProfile, TNotNull<UHierarchyTable*> Table, EUAFBlendProfileType Type)
	{
		BlendProfile->Type = Type;
		BlendProfile->CachedBlendProfileData.Init(Table, BlendProfile->GetEngineType());
		BlendProfile->Skeleton = BlendProfile->CachedBlendProfileData.GetSkeleton();
	}

	void FUAFSkeletonBlendMaskTests::InitFromTable(TNotNull<UUAFSkeletonBlendMask*> BlendMask, TNotNull<UHierarchyTable*> Table)
	{
		BlendMask->CachedBlendProfileData.Init(Table, EBlendProfileMode::BlendMask);
		BlendMask->Skeleton = BlendMask->CachedBlendProfileData.GetSkeleton();
	}

	void FUAFAbstractBlendMaskTests::Init(TNotNull<UUAFAbstractBlendMask*> BlendMask, TNotNull<UAbstractSkeletonSetCollection*> SetCollection, TArray<FUAFNamedSetWeight> SetWeights)
	{
		BlendMask->SetCollection = SetCollection;
		BlendMask->SetWeights = MoveTemp(SetWeights);
	}
}

namespace UE::UAF::Tests::PerValueBlend
{
	namespace Private
	{
		template<typename AttributeType>
		void FillValues(FPoseValueBundle& Pose, const AttributeType& Value)
		{
			TBoundValueMap<AttributeType>* Map = Pose.GetBoundValueMaps().Find<AttributeType>(FAttributeMappingKey::MakeFromTo<AttributeType>());
			REQUIRE(Map != nullptr);
			Map->FillWithValue(Value);
		}

		template<typename AttributeType>
		AttributeType GetBlendedValue(const FPoseValueBundle& Pose, FName AttributeName)
		{
			const TBoundValueMap<AttributeType>* Map = Pose.GetBoundValueMaps().Find<AttributeType>(FAttributeMappingKey::MakeFromTo<AttributeType>());
			REQUIRE(Map != nullptr);

			const FAttributeSetIndex Index = Map->GetTypedSet().FindIndex(AttributeName);
			REQUIRE(Index.IsValid());
			return Map->GetValue(Index);
		}
	}

	Catch::Approx ApproxWeight(double ExpectedWeight)
	{
		return Catch::Approx(ExpectedWeight).margin(1.0e-4);
	}

	float GetBoneWeightB(const FPoseValueBundle& Output, FName BoneName)
	{
		return static_cast<float>(Private::GetBlendedValue<FBoneTransformAnimationAttribute>(Output, BoneName).Value.GetTranslation().X);
	}

	FTransform GetBoneTransform(const FPoseValueBundle& Pose, FName BoneName)
	{
		return Private::GetBlendedValue<FBoneTransformAnimationAttribute>(Pose, BoneName).Value;
	}

	float GetCurveWeightB(const FPoseValueBundle& Output, FName CurveName)
	{
		return Private::GetBlendedValue<FFloatAnimationAttribute>(Output, CurveName).Value;
	}

	float GetTransformAttributeWeightB(const FPoseValueBundle& Output, FName AttributeName)
	{
		return static_cast<float>(Private::GetBlendedValue<FTransformAnimationAttribute>(Output, AttributeName).Value.GetTranslation().X);
	}

	float GetVectorAttributeWeightB(const FPoseValueBundle& Output, FName AttributeName)
	{
		return static_cast<float>(Private::GetBlendedValue<FVectorAnimationAttribute>(Output, AttributeName).Value.X);
	}

	float GetUnboundVectorWeightB(const FPoseValueBundle& Output, FName AttributeName)
	{
		const TUnboundValueMap<FVectorAnimationAttribute>* Map = Output.GetUnboundValueMaps().Find<FVectorAnimationAttribute>();
		REQUIRE(Map != nullptr);

		const FVectorAnimationAttribute* Value = Map->Find(AttributeName);
		REQUIRE(Value != nullptr);
		return static_cast<float>(Value->Value.X);
	}

	FPerValueEvaluatorFixture::FPerValueEvaluatorFixture(TConstArrayView<FSetDesc> Sets)
	{
		SetCollection.Reset(NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), NAME_None, RF_Transient));

		Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
		{
			FReferenceSkeletonModifier Modifier(Skeleton.Get());
			Modifier.Add(FMeshBoneInfo(RootBoneName, RootBoneName.ToString(), INDEX_NONE), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo(PelvisBoneName, PelvisBoneName.ToString(), 0), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo(SpineBoneName, SpineBoneName.ToString(), 1), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo(HeadBoneName, HeadBoneName.ToString(), 2), FTransform::Identity);
		}

		// The set collection clears existing bindings, so it is assigned before anything is bound.
		Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
		REQUIRE(Binding->SetSetCollection(SetCollection.Get()));
		REQUIRE(Binding->SetSkeleton(Skeleton.Get()));

		TMap<FName, FUAFSetGuid> MemberSets;
		for (const FSetDesc& Set : Sets)
		{
			const FUAFSetGuid ParentSetGuid = Set.ParentSetName.IsNone() ? FUAFSetGuid() : SetCollection->FindSetGuid(Set.ParentSetName);
			const FUAFSetGuid SetGuid = SetCollection->AddSet(Set.SetName, ParentSetGuid);
			REQUIRE(SetGuid.IsValid());

			for (const FName Member : Set.Members)
			{
				MemberSets.Add(Member, SetGuid);
			}
		}

		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			if (const FUAFSetGuid* SetGuid = MemberSets.Find(RefSkeleton.GetBoneName(BoneIndex)))
			{
				REQUIRE(Binding->AddBoneToSet(RefSkeleton.GetBoneName(BoneIndex), *SetGuid));
			}
		}

		const UScriptStruct* FloatType = FFloatAnimationAttribute::StaticStruct();
		const UScriptStruct* TransformType = FTransformAnimationAttribute::StaticStruct();
		const UScriptStruct* VectorType = FVectorAnimationAttribute::StaticStruct();
		const TPair<FName, const UScriptStruct*> Attributes[] =
		{
			{ CurveWithEntryName, FloatType },
			{ CurveWithoutEntryName, FloatType },
			{ UE::Anim::IAnimRootMotionProvider::AttributeName, TransformType },
			{ TransformWithEntryName, TransformType },
			{ TransformWithoutEntryName, TransformType },
			{ VectorWithEntryName, VectorType },
			{ VectorWithoutEntryName, VectorType },
		};

		for (const TPair<FName, const UScriptStruct*>& Attribute : Attributes)
		{
			const FUAFSetGuid* SetGuid = MemberSets.Find(Attribute.Key);
			REQUIRE(Binding->AddAttributeToSet(Attribute.Key, Attribute.Value, SetGuid ? *SetGuid : FUAFSetGuid()));
		}

		LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));

		TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
		REQUIRE(RootContext.IsSet());

		Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
	}

	FPoseValueBundleStack FPerValueEvaluatorFixture::MakePose(float Value) const
	{
		FPoseValueBundleStack Pose(Evaluator->GetActiveNamedSet());
		Pose.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

		const FTransform Transform(FVector(Value, 0.0f, 0.0f));
		FBoneTransformAnimationAttribute BoneTransform;
		BoneTransform.Value = Transform;

		Private::FillValues(Pose, BoneTransform);
		Private::FillValues(Pose, FTransformAnimationAttribute{ Transform });
		Private::FillValues(Pose, FVectorAnimationAttribute{ FVector(Value, 0.0f, 0.0f) });
		Private::FillValues(Pose, FFloatAnimationAttribute{ Value });

		REQUIRE(Pose.GetUnboundValueMaps().FindOrAdd<FVectorAnimationAttribute>()->Add(UnboundVectorName, FVectorAnimationAttribute{ FVector(Value, 0.0f, 0.0f) }));
		return Pose;
	}

	FPoseValueBundleCoWRef FPerValueEvaluatorFixture::Blend(FUAFBlendTwoPerValueAnimOp& Op)
	{
		return Blend(Op, FPoseValueBundleCoWRef::MakeFrom(MakePose(0.0f)), FPoseValueBundleCoWRef::MakeFrom(MakePose(1.0f)));
	}

	FPoseValueBundleCoWRef FPerValueEvaluatorFixture::Blend(FUAFAnimOp& Op, FPoseValueBundleCoWRef&& InputA, FPoseValueBundleCoWRef&& InputB)
	{
		Evaluator->GetEvaluationStack().Push(MoveTemp(InputA));
		Evaluator->GetEvaluationStack().Push(MoveTemp(InputB));
		Op.EvaluateValues(*Evaluator);

		REQUIRE(Evaluator->GetEvaluationStack().Num() == 1);
		return Evaluator->GetEvaluationStack().Pop();
	}

	TStrongObjectPtr<UUAFAbstractBlendMask> FPerValueEvaluatorFixture::MakeAbstractBlendMask(TConstArrayView<FSetWeightDesc> SetWeights) const
	{
		TArray<FUAFNamedSetWeight> NamedSetWeights;
		for (const FSetWeightDesc& SetWeight : SetWeights)
		{
			const FUAFSet* Set = SetCollection->GetSetHierarchy().FindByPredicate([&SetWeight](const FUAFSet& InSet)
				{
					return InSet.SetName == SetWeight.SetName;
				});
			REQUIRE(Set != nullptr);

			FUAFNamedSetWeight& NamedSetWeight = NamedSetWeights.AddDefaulted_GetRef();
			NamedSetWeight.SetGuid = Set->Guid;
			NamedSetWeight.ParentSetGuid = Set->ParentGuid;
			NamedSetWeight.Weight = SetWeight.Weight;
			NamedSetWeight.bIsOverridden = true;
		}

		TStrongObjectPtr<UUAFAbstractBlendMask> BlendMask(NewObject<UUAFAbstractBlendMask>(GetTransientPackage(), NAME_None, RF_Transient));
		FUAFAbstractBlendMaskTests::Init(BlendMask.Get(), SetCollection.Get(), MoveTemp(NamedSetWeights));
		return BlendMask;
	}

	FSkeletonTable::FSkeletonTable(TNotNull<USkeleton*> Skeleton, TNotNull<const UScriptStruct*> ElementType)
		: Table(NewObject<UHierarchyTable>(GetTransientPackage(), NAME_None, RF_Transient))
	{
		FInstancedStruct TableMetadata;
		TableMetadata.InitializeAs<FHierarchyTable_TableType_Skeleton>();
		TableMetadata.GetMutable<FHierarchyTable_TableType_Skeleton>().Skeleton = Skeleton;
		Table->Initialize(TableMetadata, ElementType);

		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			AddEntry(RefSkeleton.GetBoneName(BoneIndex), RefSkeleton.GetParentIndex(BoneIndex), ESkeletonHierarchyTable_TablePayloadEntryType::Bone);
		}

		SetValue(RefSkeleton.GetBoneName(0), 1.0f);
	}

	void FSkeletonTable::AddCurve(FName CurveName, FName ParentBoneName)
	{
		AddEntry(CurveName, FindEntryIndex(ParentBoneName), ESkeletonHierarchyTable_TablePayloadEntryType::Curve);
	}

	void FSkeletonTable::AddAttribute(FName AttributeName, FName ParentBoneName)
	{
		AddEntry(AttributeName, FindEntryIndex(ParentBoneName), ESkeletonHierarchyTable_TablePayloadEntryType::Attribute);
	}

	void FSkeletonTable::SetValue(FName EntryName, float Value)
	{
		FInstancedStruct Payload = Table->CreateDefaultValue();
		if (FHierarchyTable_ElementType_Float* FloatPayload = Payload.GetMutablePtr<FHierarchyTable_ElementType_Float>())
		{
			FloatPayload->Value = Value;
		}
		else
		{
			Payload.GetMutable<FHierarchyTable_ElementType_Mask>().Value = Value;
		}

		Table->GetMutableTableEntry(FindEntryIndex(EntryName))->Payload = MoveTemp(Payload);
	}

	void FSkeletonTable::AddEntry(FName EntryName, int32 ParentIndex, ESkeletonHierarchyTable_TablePayloadEntryType EntryType)
	{
		FHierarchyTableEntryData Entry;
		Entry.OwnerTable = Table.Get();
		Entry.Identifier = EntryName;
		Entry.Parent = ParentIndex;
		Entry.TablePayload.InitializeAs<FHierarchyTable_TablePayloadType_Skeleton>();
		Entry.TablePayload.GetMutable<FHierarchyTable_TablePayloadType_Skeleton>().EntryType = EntryType;
		REQUIRE(Table->AddEntry(Entry) != INDEX_NONE);
	}

	int32 FSkeletonTable::FindEntryIndex(FName EntryName) const
	{
		const int32 EntryIndex = Table->GetTableEntryIndex(EntryName);
		REQUIRE(EntryIndex != INDEX_NONE);
		return EntryIndex;
	}

	FBlendProfileTable::FBlendProfileTable(TNotNull<USkeleton*> Skeleton)
		: FSkeletonTable(Skeleton, FHierarchyTable_ElementType_Float::StaticStruct())
	{
	}

	TStrongObjectPtr<UUAFBlendProfile> FBlendProfileTable::MakeBlendProfile(EUAFBlendProfileType Type) const
	{
		TStrongObjectPtr<UUAFBlendProfile> BlendProfile(NewObject<UUAFBlendProfile>(GetTransientPackage(), NAME_None, RF_Transient));
		FUAFBlendProfileTests::InitFromTable(BlendProfile.Get(), Table.Get(), Type);
		return BlendProfile;
	}

	FSkeletonBlendMaskTable::FSkeletonBlendMaskTable(TNotNull<USkeleton*> Skeleton)
		: FSkeletonTable(Skeleton, FHierarchyTable_ElementType_Mask::StaticStruct())
	{
	}

	TStrongObjectPtr<UUAFSkeletonBlendMask> FSkeletonBlendMaskTable::MakeBlendMask() const
	{
		TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask(NewObject<UUAFSkeletonBlendMask>(GetTransientPackage(), NAME_None, RF_Transient));
		FUAFSkeletonBlendMaskTests::InitFromTable(BlendMask.Get(), Table.Get());
		return BlendMask;
	}
}
