// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimationDataSource.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "RigUnit_UAFLabel.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAFInputPoseValueBundleDataSource.h"
#include "Units/RigUnitContext.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ControlRig::Tests
{
	// Attribute and bone names the fixture partitions across the two sibling sets.
	static const FName UpperBodyFloatAttribute = TEXT("UpperBodyFloat");
	static const FName LowerBodyFloatAttribute = TEXT("LowerBodyFloat");
	static const FName UpperBodyBone = TEXT("Head");
	static const FName LowerBodyBone = TEXT("Foot");

	// In the active set but deliberately absent from the rig hierarchy, so the hierarchy lookup is the only
	// thing that can reject it. LowerBodyBone is the mirror case: present in the hierarchy, outside the set.
	static const FName UpperBodyBoneMissingFromHierarchy = TEXT("Neck");

	/**
	 * Builds a skeleton partitioned into two sibling sets, a label collection whose labels are bound to attributes in each,
	 * a pose over the active (upper body) set, and a rig hierarchy.
	 */
	struct FLabelUnitFixture
	{
		// The schema owns the memory of every named and typed set the fixture hands out.
		TStrongObjectPtr<UUAFAttributeSchema> Schema;
		const FNamedSetSchema* UpperBodySet = nullptr;

		UAbstractSkeletonLabelCollection* LabelCollection = nullptr;
		UAbstractSkeletonLabelBinding* LabelBinding = nullptr;

		TUniquePtr<FPoseValueBundleHeap> Pose;

		URigHierarchy* Hierarchy = nullptr;
		UAnimationDataSourceRegistry* DataSourceRegistry = nullptr;
		UUAFInputPoseValueBundleDataSource* InputPoseDataSource = nullptr;

		FControlRigExecuteContext ExecuteContext;

		// Returns a reference to the named label, or a default reference if the label was never added.
		FUAFLabelReference MakeLabelReference(FName LabelName) const
		{
			for (const FUAFLabel& Label : LabelCollection->GetLabels())
			{
				if (Label.Label == LabelName)
				{
					return FUAFLabelReference(LabelCollection, Label.Guid);
				}
			}

			return FUAFLabelReference();
		}

		void Build()
		{
			USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), USkeleton::StaticClass(), TEXT("TestSkeletonAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create skeleton asset", Skeleton != nullptr);

			{
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(UpperBodyBone, UpperBodyBone.ToString(), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(LowerBodyBone, LowerBodyBone.ToString(), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(UpperBodyBoneMissingFromHierarchy, UpperBodyBoneMissingFromHierarchy.ToString(), 0), FTransform::Identity);
			}

			UAbstractSkeletonSetBinding* SetBinding = NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), UAbstractSkeletonSetBinding::StaticClass(), TEXT("TestSetBindingAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create set binding asset", SetBinding != nullptr);
			SetBinding->AddDefaultAttributes();

			REQUIRE_MESSAGE("Failed to set skeleton on the set binding", SetBinding->SetSkeleton(Skeleton));

			UAbstractSkeletonSetCollection* SetCollection = NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), UAbstractSkeletonSetCollection::StaticClass(), TEXT("TestSetCollectionAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create set collection asset", SetCollection != nullptr);

			const FUAFSetGuid FullBodySetGuid = SetCollection->AddSet(TEXT("FullBody"), FUAFSetGuid());
			const FUAFSetGuid UpperBodySetGuid = SetCollection->AddSet(TEXT("UpperBody"), FullBodySetGuid);
			const FUAFSetGuid LowerBodySetGuid = SetCollection->AddSet(TEXT("LowerBody"), FullBodySetGuid);

			REQUIRE_MESSAGE("Failed to set set collection on the set binding", SetBinding->SetSetCollection(SetCollection));

			SetBinding->AddBoneToSet(TEXT("Root"), FullBodySetGuid);
			SetBinding->AddBoneToSet(UpperBodyBone, UpperBodySetGuid);
			SetBinding->AddBoneToSet(UpperBodyBoneMissingFromHierarchy, UpperBodySetGuid);
			SetBinding->AddBoneToSet(LowerBodyBone, LowerBodySetGuid);

			SetBinding->AddAttributeToSet(UpperBodyFloatAttribute, FFloatAnimationAttribute::StaticStruct(), UpperBodySetGuid);
			SetBinding->AddAttributeToSet(LowerBodyFloatAttribute, FFloatAnimationAttribute::StaticStruct(), LowerBodySetGuid);

			Schema = TStrongObjectPtr<UUAFAttributeSchema>(MakeAttributeSchema(SetBinding, nullptr));
			REQUIRE_MESSAGE("Attribute schema should be valid", Schema.IsValid());

			UpperBodySet = Schema->FindNamedSet(TEXT("UpperBody"));
			REQUIRE_MESSAGE("UpperBody named set should be valid", UpperBodySet != nullptr);

			// Labels: one per attribute type under test, plus a deliberately mistyped pairing.
			LabelCollection = NewObject<UAbstractSkeletonLabelCollection>(GetTransientPackage(), UAbstractSkeletonLabelCollection::StaticClass(), TEXT("TestLabelCollectionAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create label collection asset", LabelCollection != nullptr);

			REQUIRE_MESSAGE("Failed to add InSetFloat label", LabelCollection->AddLabel(TEXT("InSetFloat"), FFloatAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add OutOfSetFloat label", LabelCollection->AddLabel(TEXT("OutOfSetFloat"), FFloatAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add UnboundFloat label", LabelCollection->AddLabel(TEXT("UnboundFloat"), FFloatAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add IntegerLabel label", LabelCollection->AddLabel(TEXT("IntegerLabel"), FIntegerAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add InSetBone label", LabelCollection->AddLabel(TEXT("InSetBone"), FBoneTransformAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add OutOfSetBone label", LabelCollection->AddLabel(TEXT("OutOfSetBone"), FBoneTransformAnimationAttribute::StaticStruct()));
			REQUIRE_MESSAGE("Failed to add MissingBone label", LabelCollection->AddLabel(TEXT("MissingBone"), FBoneTransformAnimationAttribute::StaticStruct()));

			LabelBinding = NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), UAbstractSkeletonLabelBinding::StaticClass(), TEXT("TestLabelBindingAsset"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create label binding asset", LabelBinding != nullptr);
			REQUIRE_MESSAGE("Failed to set skeleton on the label binding", LabelBinding->SetSkeleton(Skeleton));

			// UnboundFloat is deliberately left unbound.
			REQUIRE_MESSAGE("Failed to bind InSetFloat", LabelBinding->BindAttribute(MakeLabelReference(TEXT("InSetFloat")), UpperBodyFloatAttribute));
			REQUIRE_MESSAGE("Failed to bind OutOfSetFloat", LabelBinding->BindAttribute(MakeLabelReference(TEXT("OutOfSetFloat")), LowerBodyFloatAttribute));
			REQUIRE_MESSAGE("Failed to bind IntegerLabel", LabelBinding->BindAttribute(MakeLabelReference(TEXT("IntegerLabel")), UpperBodyFloatAttribute));
			REQUIRE_MESSAGE("Failed to bind InSetBone", LabelBinding->BindAttribute(MakeLabelReference(TEXT("InSetBone")), UpperBodyBone));
			REQUIRE_MESSAGE("Failed to bind OutOfSetBone", LabelBinding->BindAttribute(MakeLabelReference(TEXT("OutOfSetBone")), LowerBodyBone));
			REQUIRE_MESSAGE("Failed to bind MissingBone", LabelBinding->BindAttribute(MakeLabelReference(TEXT("MissingBone")), UpperBodyBoneMissingFromHierarchy));

			Pose = MakeUnique<FPoseValueBundleHeap>(*UpperBodySet);

			Hierarchy = NewObject<URigHierarchy>(GetTransientPackage(), URigHierarchy::StaticClass(), TEXT("TestRigHierarchy"), RF_Transient);
			REQUIRE_MESSAGE("Failed to create rig hierarchy", Hierarchy != nullptr);

			URigHierarchyController* Controller = Hierarchy->GetController(true);
			REQUIRE_MESSAGE("Failed to create rig hierarchy controller", Controller != nullptr);

			// LowerBodyBone is present here so the out-of-set bone case can only fail on the set check.
			// UpperBodyBoneMissingFromHierarchy is omitted so its case can only fail on the hierarchy check.
			Controller->AddBone(UpperBodyBone, FRigElementKey(), FTransform::Identity);
			Controller->AddBone(LowerBodyBone, FRigElementKey(), FTransform::Identity);

			DataSourceRegistry = NewObject<UAnimationDataSourceRegistry>(GetTransientPackage(), UAnimationDataSourceRegistry::StaticClass(), TEXT("TestDataSourceRegistry"), RF_Transient);
			InputPoseDataSource = NewObject<UUAFInputPoseValueBundleDataSource>(GetTransientPackage(), UUAFInputPoseValueBundleDataSource::StaticClass(), TEXT("TestInputPoseDataSource"), RF_Transient);
			DataSourceRegistry->RegisterDataSource(UUAFInputPoseValueBundleDataSource::GetKey(), InputPoseDataSource);

			InputPoseDataSource->SetPoseValueBundle(Pose.Get());
			InputPoseDataSource->SetActiveNamedSet(*UpperBodySet);
			InputPoseDataSource->SetLabelBinding(LabelBinding);

			ExecuteContext.Hierarchy = Hierarchy;
			ExecuteContext.UnitContext.DataSourceRegistry = DataSourceRegistry;
		}

		// Adds a float map over the active set and writes Value into the named attribute.
		void SetFloatAttributeValue(FName AttributeName, float Value)
		{
			TBoundValueMap<FFloatAnimationAttribute>* FloatValues =
				Pose->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>());
			REQUIRE_MESSAGE("Float bound value map should be valid", FloatValues != nullptr);

			const FAttributeSetIndex Index = FloatValues->GetTypedSet().FindIndex(AttributeName);
			REQUIRE_MESSAGE("Attribute should be present in the active set", Index.IsValid());

			FloatValues->SetValue(Index, FFloatAnimationAttribute{ Value });
		}
	};

	TEST_CASE("UAF.ControlRig.ResolveUAFLabel", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		FLabelUnitFixture Fixture;
		Fixture.Build();

		SECTION("Float label bound inside the active set resolves")
		{
			Fixture.SetFloatAttributeValue(UpperBodyFloatAttribute, 0.75f);

			FRigUnit_ResolveUAFLabel_Float Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("InSetFloat"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Label should have resolved", Unit.Found);
			CHECK_MESSAGE("Unexpected resolved value", Unit.Value == 0.75f);
		}

		SECTION("Float label bound outside the active set returns a defaulted value")
		{
			Fixture.SetFloatAttributeValue(UpperBodyFloatAttribute, 0.75f);

			FRigUnit_ResolveUAFLabel_Float Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("OutOfSetFloat"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Label outside the active set should not resolve", !Unit.Found);
			CHECK_MESSAGE("Value should be left defaulted", Unit.Value == 0.0f);
		}

		SECTION("Label of the wrong type does not resolve")
		{
			Fixture.SetFloatAttributeValue(UpperBodyFloatAttribute, 0.75f);

			// An integer label on a float unit: the attribute is in the active set, only the type disagrees.
			FRigUnit_ResolveUAFLabel_Float Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("IntegerLabel"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Mistyped label should not resolve", !Unit.Found);
			CHECK_MESSAGE("Value should be left defaulted", Unit.Value == 0.0f);
		}

		SECTION("Unbound label does not resolve")
		{
			FRigUnit_ResolveUAFLabel_Float Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("UnboundFloat"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Unbound label should not resolve", !Unit.Found);
			CHECK_MESSAGE("Value should be left defaulted", Unit.Value == 0.0f);
		}

		SECTION("Missing data source does not resolve")
		{
			FControlRigExecuteContext EmptyContext;
			EmptyContext.Hierarchy = Fixture.Hierarchy;

			FRigUnit_ResolveUAFLabel_Float Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("InSetFloat"));
			Unit.Execute(EmptyContext);

			CHECK_MESSAGE("Label should not resolve without a data source", !Unit.Found);
			CHECK_MESSAGE("Value should be left defaulted", Unit.Value == 0.0f);
		}

		SECTION("Bone label inside the active set resolves to a hierarchy key")
		{
			FRigUnit_ResolveUAFLabel_BoneKey Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("InSetBone"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Bone label should have resolved", Unit.Found);
			CHECK_MESSAGE("Unexpected resolved bone", Unit.Value == FRigElementKey(UpperBodyBone, ERigElementType::Bone));
		}

		SECTION("Bone label outside the active set returns an invalid key")
		{
			FRigUnit_ResolveUAFLabel_BoneKey Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("OutOfSetBone"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Bone label outside the active set should not resolve", !Unit.Found);
			CHECK_MESSAGE("Key should be left invalid", !Unit.Value.IsValid());
		}

		SECTION("Bone label naming a bone absent from the hierarchy returns an invalid key")
		{
			FRigUnit_ResolveUAFLabel_BoneKey Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("MissingBone"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Bone absent from the hierarchy should not resolve", !Unit.Found);
			CHECK_MESSAGE("Key should be left invalid", !Unit.Value.IsValid());
		}

		SECTION("Bone transform label outside the active set returns an identity transform")
		{
			FRigUnit_ResolveUAFLabel_BoneTransform Unit;
			Unit.Label.LabelReference = Fixture.MakeLabelReference(TEXT("OutOfSetBone"));
			Unit.Execute(Fixture.ExecuteContext);

			CHECK_MESSAGE("Bone label outside the active set should not resolve", !Unit.Found);
			CHECK_MESSAGE("Transform should be left defaulted", Unit.Value.Equals(FTransform::Identity));
		}
	}
}
