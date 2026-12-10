// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/UAFNotifyHandler_EditorData.h"

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Notify/RigUnit_HandleNotifyEvents.h"
#include "Notify/RigVMTrait_UAFNotifyParameters.h"
#include "Notify/UAFNotifyHandler.h"
#include "Param/ParamType.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UncookedOnlyUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyHandler_EditorData)

TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> UUAFNotifyHandler_EditorData::GetEntryClasses() const
{
	static const TSubclassOf<UUAFRigVMAssetEntry> Classes[] =
	{
		UAnimNextEventGraphEntry::StaticClass(),
		UAnimNextVariableEntry::StaticClass(),
		UUAFSharedVariablesEntry::StaticClass(),
	};

	return Classes;
}

namespace UE::UAF::UncookedOnly::Notify::Private
{
	static bool ShouldExposeProperty(const FProperty* InProperty)
	{
		if (InProperty == nullptr || InProperty->HasMetaData(TEXT("Hidden")))
		{
			return false;
		}
		const bool bEditAnywhere = InProperty->HasAnyPropertyFlags(CPF_Edit) && !InProperty->HasAnyPropertyFlags(CPF_DisableEditOnInstance);
		const bool bBlueprintReadable = InProperty->HasAnyPropertyFlags(CPF_BlueprintVisible);
		return bEditAnywhere || bBlueprintReadable;
	}

	// Engine-inherited property (Not a user authored property). Excluded from pins.
	static bool IsInheritedEngineProperty(const FProperty* InProperty)
	{
		const UStruct* OwnerStruct = InProperty->GetOwnerStruct();
		if (OwnerStruct == nullptr)
		{
			return false;
		}

		const UClass* OwnerClass = Cast<UClass>(OwnerStruct);
		if (OwnerClass == nullptr)
		{
			return false;
		}

		return UAnimNotify::StaticClass()->IsChildOf(OwnerClass) || UAnimNotifyState::StaticClass()->IsChildOf(OwnerClass);
	}

	static FString BuildTraitDefaultValue(const UClass* InNotifyClass)
	{
		FRigVMTrait_UAFNotifyParameters Trait;
		Trait.NotifyClass = const_cast<UClass*>(InNotifyClass);

		for (TFieldIterator<FProperty> It(InNotifyClass); It; ++It)
		{
			FProperty* Property = *It;
			if (!ShouldExposeProperty(Property) || IsInheritedEngineProperty(Property))
			{
				continue;
			}

			const FAnimNextParamType Type = FAnimNextParamType::FromProperty(Property);
			if (!Type.IsValid())
			{
				continue;
			}

			Trait.Parameters.Emplace(Property->GetFName(), Type);
		}

		FString Out;
		FRigVMTrait_UAFNotifyParameters::StaticStruct()->ExportText(Out, &Trait, &Trait, nullptr, PPF_None, nullptr);
		return Out;
	}

	// Stable attach name so recompile drops and reattaches the trait in place.
	static const FName GTraitAttachName(TEXT("NotifyParameters"));

	// Read the attached trait off the pin default. False if none.
	static bool TryReadAttachedTrait(URigVMNode* InNode, FRigVMTrait_UAFNotifyParameters& OutTrait)
	{
		URigVMPin* TraitPin = InNode->FindPin(GTraitAttachName.ToString());
		if (TraitPin == nullptr || !TraitPin->IsTraitPin())
		{
			return false;
		}

		if (TraitPin->GetScriptStruct() != FRigVMTrait_UAFNotifyParameters::StaticStruct())
		{
			return false;
		}

		const FString DefaultValue = TraitPin->GetDefaultValue();
		if (DefaultValue.IsEmpty())
		{
			return true;
		}

		FRigVMPinDefaultValueImportErrorContext ErrorPipe;
		FRigVMTrait_UAFNotifyParameters::StaticStruct()->ImportText(*DefaultValue, &OutTrait, nullptr, PPF_SerializedAsImportText, &ErrorPipe, FRigVMTrait_UAFNotifyParameters::StaticStruct()->GetName());
		return ErrorPipe.NumErrors == 0;
	}


	// Idempotent. Keep the trait if it already targets InNotifyClass.
	static void RefreshTraitOnNode(URigVMController* InController, URigVMNode* InNode, const UClass* InNotifyClass)
	{
		if (InController == nullptr || InNode == nullptr || InNotifyClass == nullptr)
		{
			return;
		}

		FRigVMTrait_UAFNotifyParameters ExistingTrait;
		const bool bExists = TryReadAttachedTrait(InNode, ExistingTrait);
		if (bExists && ExistingTrait.NotifyClass.Get() == InNotifyClass)
		{
			return;
		}

		if (bExists)
		{
			InController->RemoveTrait(InNode, GTraitAttachName, /*bSetupUndoRedo=*/ false);
		}

		const FString TraitDefaultValue = BuildTraitDefaultValue(InNotifyClass);
		InController->AddTrait(InNode, FRigVMTrait_UAFNotifyParameters::StaticStruct(), GTraitAttachName, TraitDefaultValue, /*InPinIndex=*/ -1, /*bSetupUndoRedo=*/ false);
	}
}

void UUAFNotifyHandler_EditorData::OnPreCompileAsset(FRigVMCompileSettings& InSettings)
{
	using namespace UE::UAF::UncookedOnly::Notify::Private;

	UUAFNotifyHandler* Handler = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFNotifyHandler>(this);
	UClass* NotifyClass = Handler->GetNotifyClass().LoadSynchronous();
	if (NotifyClass == nullptr)
	{
		// No class chosen - leave nodes without traits.
		return;
	}

	auto IsNotifyEventNode = [](const URigVMUnitNode* InUnitNode) -> bool
	{
		const UScriptStruct* ScriptStruct = InUnitNode != nullptr ? InUnitNode->GetScriptStruct() : nullptr;
		return ScriptStruct == FRigUnit_HandleNotify::StaticStruct()
			|| ScriptStruct == FRigUnit_HandleNotifyBegin::StaticStruct()
			|| ScriptStruct == FRigUnit_HandleNotifyTick::StaticStruct()
			|| ScriptStruct == FRigUnit_HandleNotifyEnd::StaticStruct();
	};

	for (URigVMGraph* Graph : RigVMClient.GetAllModels(/*bIncludeFunctionLibrary=*/ false, /*bRecursive=*/ true))
	{
		if (Graph == nullptr)
		{
			continue;
		}
		URigVMController* Controller = RigVMClient.GetOrCreateController(Graph);
		if (Controller == nullptr)
		{
			continue;
		}

		// Snapshot nodes - RefreshTraitOnNode mutates pins, not the node array.
		const TArray<URigVMNode*> Nodes = Graph->GetNodes();
		for (URigVMNode* Node : Nodes)
		{
			URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node);
			if (!IsNotifyEventNode(UnitNode))
			{
				continue;
			}

			RefreshTraitOnNode(Controller, UnitNode, NotifyClass);
		}
	}
}
