// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextTest.h"
#include "Animation/TrajectoryTypes.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "CQTest.h"
#include "Misc/FeedbackContext.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextVariableReference.h"

namespace UE::UAF::Tests
{

// The Pose History node desc is private to its module, so these tests reach it through reflection.
TEST_CLASS(FUAFPoseHistoryOutputTests, "Animation.UAF.Functional")
{
	const UScriptStruct* DescStruct = nullptr;
	const UScriptStruct* ReferenceStruct = nullptr;
	const FStructProperty* PoseHistoryProperty = nullptr;

	BEFORE_EACH()
	{
		DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.UAFPoseHistoryNodeDesc"));
		ASSERT_THAT(IsNotNull(DescStruct));
		ReferenceStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/PoseSearch.PoseHistoryReference"));
		ASSERT_THAT(IsNotNull(ReferenceStruct));
		PoseHistoryProperty = CastField<FStructProperty>(DescStruct->FindPropertyByName(TEXT("PoseHistory")));
		ASSERT_THAT(IsNotNull(PoseHistoryProperty));
		ASSERT_THAT(IsTrue(PoseHistoryProperty->Struct == FBindableOutputStruct::StaticStruct()));
	}

	const FBindableOutputStruct& GetPoseHistory(const FInstancedStruct& InDesc) const
	{
		return *PoseHistoryProperty->ContainerPtrToValuePtr<FBindableOutputStruct>(InDesc.GetMemory());
	}

	TEST_METHOD(NewNodes_WritePoseHistoryReferences)
	{
		TestCommandBuilder.Do([this]()
		{
			FInstancedStruct Desc;
			Desc.InitializeAs(DescStruct);
			const FBindableOutputStruct& PoseHistory = GetPoseHistory(Desc);
			ASSERT_THAT(IsFalse(PoseHistory.HasBinding()));
			ASSERT_THAT(IsTrue(PoseHistory.StructClass == ReferenceStruct));
		});
	}

	// Pin text saved before write bindings held a plain variable reference in this field.
	TEST_METHOD(LegacyPinText_MigratesToATypedWriteBinding)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFSharedVariables* Provider = NewObject<UUAFSharedVariables>(GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UUAFSharedVariables::StaticClass(), TEXT("PoseHistoryProvider")));
			const FAnimNextVariableReference Previous = FAnimNextVariableReference::FromNameUnqualified(TEXT("History"), Provider);
			FString ReferenceText;
			FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceText, &Previous, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);

			FInstancedStruct Desc;
			Desc.InitializeAs(DescStruct);
			const FString LegacyText = FString::Printf(TEXT("(PoseHistory=%s)"), *ReferenceText);
			ASSERT_THAT(IsNotNull(DescStruct->ImportText(*LegacyText, Desc.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, GWarn, DescStruct->GetName())));

			const FBindableOutputStruct& PoseHistory = GetPoseHistory(Desc);
			ASSERT_THAT(IsTrue(PoseHistory.HasBinding()));
			ASSERT_THAT(IsTrue(PoseHistory.GetBinding()->TargetVariable == Previous));
			ASSERT_THAT(AreEqual(EUAFBindingTargetType::Variable, PoseHistory.GetBinding()->TargetType));
			ASSERT_THAT(IsTrue(PoseHistory.StructClass == ReferenceStruct));
		});
	}

	// An empty legacy reference leaves the node unbound rather than bound to None.
	TEST_METHOD(LegacyEmptyReference_LeavesTheNodeUnbound)
	{
		TestCommandBuilder.Do([this]()
		{
			const FAnimNextVariableReference Empty;
			FString ReferenceText;
			FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceText, &Empty, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);

			FInstancedStruct Desc;
			Desc.InitializeAs(DescStruct);
			const FString LegacyText = FString::Printf(TEXT("(PoseHistory=%s)"), *ReferenceText);
			ASSERT_THAT(IsNotNull(DescStruct->ImportText(*LegacyText, Desc.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, GWarn, DescStruct->GetName())));
			ASSERT_THAT(IsFalse(GetPoseHistory(Desc).HasBinding()));
			ASSERT_THAT(IsTrue(GetPoseHistory(Desc).StructClass == ReferenceStruct));
		});
	}
};

// Legacy text and defaults for the input bindings that used to be plain variable references.
// The descs are private to their module, so these tests reach them through reflection.
TEST_CLASS(FUAFLegacyInputBindingTests, "Animation.UAF.Functional")
{
	static FString ExportReference(const FAnimNextVariableReference& Reference)
	{
		FString Text;
		FAnimNextVariableReference::StaticStruct()->ExportText(Text, &Reference, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
		return Text;
	}

	static FAnimNextVariableReference MakeReference(FName Name)
	{
		UUAFSharedVariables* Provider = NewObject<UUAFSharedVariables>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UUAFSharedVariables::StaticClass(), TEXT("InputBindingProvider")));
		return FAnimNextVariableReference::FromNameUnqualified(Name, Provider);
	}

	// Imports "(Property=<legacy reference text>,Sibling)" into a new desc and returns the property's bindable.
	const FBindableStruct* ImportLegacy(const UScriptStruct* DescStruct, FInstancedStruct& OutDesc, FName PropertyName, const FAnimNextVariableReference& Reference, const FString& SiblingText = FString())
	{
		OutDesc.InitializeAs(DescStruct);
		const FString Text = SiblingText.IsEmpty()
			? FString::Printf(TEXT("(%s=%s)"), *PropertyName.ToString(), *ExportReference(Reference))
			: FString::Printf(TEXT("(%s=%s,%s)"), *PropertyName.ToString(), *ExportReference(Reference), *SiblingText);
		if (DescStruct->ImportText(*Text, OutDesc.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, GWarn, DescStruct->GetName()) == nullptr)
		{
			return nullptr;
		}
		return GetBindable(DescStruct, OutDesc, PropertyName);
	}

	static const FBindableStruct* GetBindable(const UScriptStruct* DescStruct, const FInstancedStruct& Desc, FName PropertyName)
	{
		const FStructProperty* Property = CastField<FStructProperty>(DescStruct->FindPropertyByName(PropertyName));
		return Property && Property->Struct == FBindableStruct::StaticStruct()
			? Property->ContainerPtrToValuePtr<FBindableStruct>(Desc.GetMemory())
			: nullptr;
	}

	TEST_METHOD(PoseHistoryNodeTrajectory_DefaultsToAnUnboundTrajectory)
	{
		TestCommandBuilder.Do([this]()
		{
			const UScriptStruct* DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.UAFPoseHistoryNodeDesc"));
			ASSERT_THAT(IsNotNull(DescStruct));
			FInstancedStruct Desc;
			Desc.InitializeAs(DescStruct);
			const FBindableStruct* Trajectory = GetBindable(DescStruct, Desc, TEXT("Trajectory"));
			ASSERT_THAT(IsNotNull(Trajectory));
			ASSERT_THAT(IsFalse(Trajectory->HasBinding()));
			ASSERT_THAT(IsTrue(Trajectory->GetStructClass() == FTransformTrajectory::StaticStruct()));
		});
	}

	// Pin text saved before Trajectory was a bindable held a plain variable reference.
	// The sibling field after it checks that the import stops where the reference ends.
	TEST_METHOD(PoseHistoryNodeTrajectory_LegacyPinTextMigratesToABinding)
	{
		TestCommandBuilder.Do([this]()
		{
			const UScriptStruct* DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.UAFPoseHistoryNodeDesc"));
			ASSERT_THAT(IsNotNull(DescStruct));
			const FAnimNextVariableReference Previous = MakeReference(TEXT("Trajectory"));
			FInstancedStruct Desc;
			const FBindableStruct* Trajectory = ImportLegacy(DescStruct, Desc, TEXT("Trajectory"), Previous, TEXT("PoseCount=7"));
			ASSERT_THAT(IsNotNull(Trajectory));
			ASSERT_THAT(IsTrue(Trajectory->HasBinding()));
			ASSERT_THAT(IsTrue(Trajectory->GetBinding()->SourceVariable == Previous));
			ASSERT_THAT(AreEqual(EUAFBindingSourceType::Variable, Trajectory->GetBinding()->SourceType));
			ASSERT_THAT(IsTrue(Trajectory->GetStructClass() == FTransformTrajectory::StaticStruct()));
			const FIntProperty* PoseCount = CastField<FIntProperty>(DescStruct->FindPropertyByName(TEXT("PoseCount")));
			ASSERT_THAT(IsNotNull(PoseCount));
			ASSERT_THAT(AreEqual(7, PoseCount->GetPropertyValue_InContainer(Desc.GetMemory())));
		});
	}

	TEST_METHOD(PoseHistoryNodeTrajectory_LegacyEmptyReferenceLeavesTheNodeUnbound)
	{
		TestCommandBuilder.Do([this]()
		{
			const UScriptStruct* DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.UAFPoseHistoryNodeDesc"));
			ASSERT_THAT(IsNotNull(DescStruct));
			FInstancedStruct Desc;
			const FBindableStruct* Trajectory = ImportLegacy(DescStruct, Desc, TEXT("Trajectory"), FAnimNextVariableReference());
			ASSERT_THAT(IsNotNull(Trajectory));
			ASSERT_THAT(IsFalse(Trajectory->HasBinding()));
			ASSERT_THAT(IsTrue(Trajectory->GetStructClass() == FTransformTrajectory::StaticStruct()));
		});
	}

	TEST_METHOD(MotionMatchingNodePoseHistory_DefaultsToAnUnboundReference)
	{
		TestCommandBuilder.Do([this]()
		{
			const UScriptStruct* DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.MotionMatchingNodeDesc"));
			const UScriptStruct* ReferenceStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/PoseSearch.PoseHistoryReference"));
			ASSERT_THAT(IsNotNull(DescStruct));
			ASSERT_THAT(IsNotNull(ReferenceStruct));
			FInstancedStruct Desc;
			Desc.InitializeAs(DescStruct);
			const FBindableStruct* PoseHistory = GetBindable(DescStruct, Desc, TEXT("PoseHistory"));
			ASSERT_THAT(IsNotNull(PoseHistory));
			ASSERT_THAT(IsFalse(PoseHistory->HasBinding()));
			ASSERT_THAT(IsTrue(PoseHistory->GetStructClass() == ReferenceStruct));
		});
	}

	TEST_METHOD(MotionMatchingNodePoseHistory_LegacyPinTextMigratesToABinding)
	{
		TestCommandBuilder.Do([this]()
		{
			const UScriptStruct* DescStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFPoseSearch.MotionMatchingNodeDesc"));
			const UScriptStruct* ReferenceStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/PoseSearch.PoseHistoryReference"));
			ASSERT_THAT(IsNotNull(DescStruct));
			ASSERT_THAT(IsNotNull(ReferenceStruct));
			const FAnimNextVariableReference Previous = MakeReference(TEXT("History"));
			FInstancedStruct Desc;
			const FBindableStruct* PoseHistory = ImportLegacy(DescStruct, Desc, TEXT("PoseHistory"), Previous);
			ASSERT_THAT(IsNotNull(PoseHistory));
			ASSERT_THAT(IsTrue(PoseHistory->HasBinding()));
			ASSERT_THAT(IsTrue(PoseHistory->GetBinding()->SourceVariable == Previous));
			ASSERT_THAT(IsTrue(PoseHistory->GetStructClass() == ReferenceStruct));
		});
	}
};

} // namespace UE::UAF::Tests

#endif
