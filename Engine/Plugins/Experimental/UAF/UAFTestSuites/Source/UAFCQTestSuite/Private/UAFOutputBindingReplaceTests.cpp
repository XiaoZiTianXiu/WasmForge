// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFBindingDependencyTestData.h"
#include "UAFTestsUtilities.h"
#include "AnimNextTest.h"
#include "AnimNextExports.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "CQTest.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

namespace UE::UAF::Tests
{

// Rename and replace must follow variables into write bindings, or renamed variables leave
// node outputs writing nowhere.
TEST_CLASS(FUAFOutputBindingReplaceTests, "Animation.UAF.Functional")
{
	UUAFSystem* System = nullptr;
	UUAFRigVMAssetEditorData* EditorData = nullptr;
	URigVMController* Controller = nullptr;
	FName RunNodeName;

	BEFORE_EACH()
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_OutputBindingReplace")));
		EditorData = UncookedOnly::FUtils::GetEditorData(System);
		ASSERT_THAT(IsNotNull(EditorData));
		Controller = CastChecked<IRigVMClientHost>(EditorData)->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));

		// Local keeps rename on the single-asset path rather than the project-wide one
		AddLocalVariable(TEXT("Speed"), FAnimNextParamType::GetType<float>(), TEXT("1.0"));
		AddLocalVariable(TEXT("Renamed"), FAnimNextParamType::GetType<float>(), TEXT("1.0"));
		AddLocalVariable(TEXT("Position"), FAnimNextParamType::GetType<FVector>(), TEXT("(X=1.0,Y=2.0,Z=3.0)"));
		AddLocalVariable(TEXT("Location"), FAnimNextParamType::GetType<FVector>(), TEXT("(X=1.0,Y=2.0,Z=3.0)"));
	}

	AFTER_EACH()
	{
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		EditorData = nullptr;
		Controller = nullptr;
		FUtils::CleanupAfterTests();
	}

	void AddLocalVariable(const TCHAR* InName, const FAnimNextParamType& InType, const TCHAR* InDefault)
	{
		IUAFRigVMVariableInterface* Entry = UAFTestsUtilities::AddVariable(System, InType, InName, InDefault);
		ASSERT_THAT(IsNotNull(Entry));
		ASSERT_THAT(IsTrue(Entry->SetVariableScope(EUAFVariableScope::Local)));
	}

	FUAFOutputPropertyBinding MakeBinding(FName InVariable, const TCHAR* InPath = TEXT("")) const
	{
		FUAFOutputPropertyBinding Binding;
		Binding.TargetVariable = FAnimNextVariableReference::FromName(InVariable, System);
		if (*InPath)
		{
			Binding.TargetType = EUAFBindingTargetType::SubProperty;
			Binding.SubPropertyPath.FromString(InPath);
		}
		return Binding;
	}

	void AddWriteNode(const FUAFOutputPropertyBinding& InBinding)
	{
		URigVMUnitNode* Node = Controller->AddUnitNodeFromStructPath(
			TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("Execute"), FVector2D::ZeroVector);
		ASSERT_THAT(IsNotNull(Node));
		RunNodeName = Node->GetFName();
		URigVMPin* Pin = Node->FindPin(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(Pin));

		TInstancedStruct<FUAFAnimNodeDesc> Base = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFBindingDependencyTestNodeDesc>();
		Base.GetMutable<FUAFBindingDependencyTestNodeDesc>().WriteValue.SetBinding(InBinding);
		FUAFAnimNodeDescEx Desc;
		Desc.SetBase(Base);
		FString Text;
		FUAFAnimNodeDescEx::StaticStruct()->ExportText(Text, &Desc, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(Pin->GetPinPath(), Text, true)));
	}

	// Reads the binding back from the pin default, independent of the resolver under test.
	TOptional<FUAFOutputPropertyBinding> ReadWriteBinding() const
	{
		const URigVMNode* Node = Controller->GetGraph()->FindNodeByName(RunNodeName);
		const URigVMPin* Pin = Node ? Node->FindPin(TEXT("AnimNode")) : nullptr;
		if (Pin == nullptr)
		{
			return {};
		}
		FUAFAnimNodeDescEx Desc;
		FUAFAnimNodeDescEx::StaticStruct()->ImportText(*Pin->GetDefaultValue(), &Desc, nullptr, PPF_SerializedAsImportText, nullptr, FUAFAnimNodeDescEx::StaticStruct()->GetName());
		const FUAFBindingDependencyTestNodeDesc* Data = Desc.GetBase().GetPtr<FUAFBindingDependencyTestNodeDesc>();
		const FUAFOutputPropertyBinding* Binding = Data ? Data->WriteValue.GetBinding() : nullptr;
		return Binding ? TOptional<FUAFOutputPropertyBinding>(*Binding) : TOptional<FUAFOutputPropertyBinding>();
	}

	void Replace(FName InFind, FName InReplace)
	{
		const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(InFind, FSoftObjectPath(System));
		const FAnimNextSoftVariableReference ReplaceWith = InReplace.IsNone()
			? FAnimNextSoftVariableReference()
			: FAnimNextSoftVariableReference::FromName(InReplace, FSoftObjectPath(System));
		UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, ReplaceWith);
	}

	// Pickers build destinations with Make. A destination that doesn't resolve changes nothing.
	TEST_METHOD(SetResolvedBinding_StampsClassesAndRejectsMissingDestinations)
	{
		TestCommandBuilder.Do(TEXT("Resolved bindings take the destination's class, failed ones leave the output alone"), [this]()
		{
			AddLocalVariable(TEXT("Mode"), FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EAnimNextModuleInitMethod>()), TEXT("None"));
			AddLocalVariable(TEXT("Sequence"), FAnimNextParamType::GetType<TObjectPtr<UAnimSequence>>(), TEXT(""));
			AddLocalVariable(TEXT("Count"), FAnimNextParamType::GetType<uint8>(), TEXT("0"));
			CastChecked<IRigVMClientHost>(EditorData)->RecompileVM();
			auto Make = [this](const TCHAR* InVariable, TConstArrayView<FName> InFieldPath = {})
			{
				return FUAFOutputPropertyBinding::Make(FAnimNextVariableReference::FromName(InVariable, System), InFieldPath);
			};

			const FUAFOutputPropertyBinding Field = Make(TEXT("Position"), { FName(TEXT("X")) });
			ASSERT_THAT(AreEqual(EUAFBindingTargetType::SubProperty, Field.TargetType));
			ASSERT_THAT(AreEqual(FString(TEXT("X")), Field.SubPropertyPath.ToString()));
			ASSERT_THAT(IsNotNull(Field.ResolveTargetProperty()));

			FBindableOutputEnum Mode;
			ASSERT_THAT(IsTrue(FBindableOutputBase::SetResolvedBinding(FBindableOutputEnum::StaticStruct(), Mode, Make(TEXT("Mode")))));
			ASSERT_THAT(IsTrue(Mode.EnumClass == StaticEnum<EAnimNextModuleInitMethod>()));

			FBindableOutputObject Sequence;
			ASSERT_THAT(IsTrue(FBindableOutputBase::SetResolvedBinding(FBindableOutputObject::StaticStruct(), Sequence, Make(TEXT("Sequence")))));
			ASSERT_THAT(IsTrue(Sequence.ObjectClass == UAnimSequence::StaticClass()));

			// A typed wrapper only takes a destination of its own kind
			FBindableOutputEnum ByteMode;
			ASSERT_THAT(IsFalse(FBindableOutputBase::SetResolvedBinding(FBindableOutputEnum::StaticStruct(), ByteMode, Make(TEXT("Count")))));
			ASSERT_THAT(IsFalse(ByteMode.HasBinding()));
			FBindableOutputObject VectorObject;
			ASSERT_THAT(IsFalse(FBindableOutputBase::SetResolvedBinding(FBindableOutputObject::StaticStruct(), VectorObject, Make(TEXT("Location")))));
			ASSERT_THAT(IsFalse(VectorObject.HasBinding()));

			FBindableOutputStruct Location;
			ASSERT_THAT(IsTrue(FBindableOutputBase::SetResolvedBinding(FBindableOutputStruct::StaticStruct(), Location, Make(TEXT("Location")))));
			ASSERT_THAT(IsTrue(Location.StructClass == TBaseStructure<FVector>::Get()));

			FBindableOutputDouble Existing;
			ASSERT_THAT(IsTrue(FBindableOutputBase::SetResolvedBinding(FBindableOutputDouble::StaticStruct(), Existing, Field)));
			ASSERT_THAT(IsFalse(FBindableOutputBase::SetResolvedBinding(FBindableOutputDouble::StaticStruct(), Existing, Make(TEXT("Position"), { FName(TEXT("Missing")) }))));
			ASSERT_THAT(IsFalse(FBindableOutputBase::SetResolvedBinding(FBindableOutputDouble::StaticStruct(), Existing, Make(TEXT("Missing")))));
			ASSERT_THAT(IsNotNull(Existing.GetBinding()));
			ASSERT_THAT(AreEqual(FString(TEXT("X")), Existing.GetBinding()->SubPropertyPath.ToString()));
		});
	}

	TEST_METHOD(Exports_ReportWriteBindingsAsWrites)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Speed")));
			FAnimNextAssetRegistryExports Exports;
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::GetExportsOfTypeForAsset<FAnimNextVariableReferenceData>(FAssetData(EditorData), Exports)));
			const FAnimNextExport* SpeedExport = Exports.Exports.FindByPredicate([](const FAnimNextExport& Export)
			{
				return Export.Identifier == FName(TEXT("Speed"));
			});
			ASSERT_THAT(IsNotNull(SpeedExport));
			const FAnimNextVariableReferenceData* Data = SpeedExport->Data.GetPtr<FAnimNextVariableReferenceData>();
			ASSERT_THAT(IsNotNull(Data));
			ASSERT_THAT(IsTrue(EnumHasAnyFlags(static_cast<EAnimNextExportedVariableFlags>(Data->Flags), EAnimNextExportedVariableFlags::Write)));
			ASSERT_THAT(IsFalse(EnumHasAnyFlags(static_cast<EAnimNextExportedVariableFlags>(Data->Flags), EAnimNextExportedVariableFlags::Read)));
		});
	}

	TEST_METHOD(Replace_RetargetsWholeVariableWrite)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Speed")));
			Replace(TEXT("Speed"), TEXT("Renamed"));
			const TOptional<FUAFOutputPropertyBinding> Binding = ReadWriteBinding();
			ASSERT_THAT(IsTrue(Binding.IsSet()));
			ASSERT_THAT(AreEqual(FName(TEXT("Renamed")), Binding->TargetVariable.GetName()));
			ASSERT_THAT(AreEqual(EUAFBindingTargetType::Variable, Binding->TargetType));
		});
	}

	TEST_METHOD(Replace_KeepsTheFieldPath)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Position"), TEXT("X")));
			Replace(TEXT("Position"), TEXT("Location"));
			const TOptional<FUAFOutputPropertyBinding> Binding = ReadWriteBinding();
			ASSERT_THAT(IsTrue(Binding.IsSet()));
			ASSERT_THAT(AreEqual(FName(TEXT("Location")), Binding->TargetVariable.GetName()));
			ASSERT_THAT(AreEqual(EUAFBindingTargetType::SubProperty, Binding->TargetType));
			ASSERT_THAT(AreEqual(FString(TEXT("X")), Binding->SubPropertyPath.ToString()));
		});
	}

	TEST_METHOD(ReplaceWithNone_ClearsTheWrite)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Speed")));
			ASSERT_THAT(IsTrue(ReadWriteBinding().IsSet()));
			Replace(TEXT("Speed"), NAME_None);
			ASSERT_THAT(IsFalse(ReadWriteBinding().IsSet()));
		});
	}

	TEST_METHOD(ReplaceOtherVariable_LeavesTheWriteAlone)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Speed")));
			Replace(TEXT("Position"), TEXT("Location"));
			const TOptional<FUAFOutputPropertyBinding> Binding = ReadWriteBinding();
			ASSERT_THAT(IsTrue(Binding.IsSet()));
			ASSERT_THAT(AreEqual(FName(TEXT("Speed")), Binding->TargetVariable.GetName()));
		});
	}

	TEST_METHOD(RenameVariable_UpdatesTheWrite)
	{
		TestCommandBuilder.Do([this]()
		{
			AddWriteNode(MakeBinding(TEXT("Position"), TEXT("Y")));
			UAnimNextVariableEntry* Entry = Cast<UAnimNextVariableEntry>(EditorData->FindEntry(TEXT("Position")));
			ASSERT_THAT(IsNotNull(Entry));
			UncookedOnly::FUtils::RenameVariable(Entry, TEXT("Heading"), true, false);
			const TOptional<FUAFOutputPropertyBinding> Binding = ReadWriteBinding();
			ASSERT_THAT(IsTrue(Binding.IsSet()));
			ASSERT_THAT(AreEqual(FName(TEXT("Heading")), Binding->TargetVariable.GetName()));
			ASSERT_THAT(AreEqual(FString(TEXT("Y")), Binding->SubPropertyPath.ToString()));
		});
	}
};

} // namespace UE::UAF::Tests

#endif
