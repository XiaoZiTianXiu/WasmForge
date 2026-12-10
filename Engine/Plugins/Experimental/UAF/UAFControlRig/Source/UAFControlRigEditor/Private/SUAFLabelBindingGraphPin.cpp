// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUAFLabelBindingGraphPin.h"

#include "EdGraph/RigVMEdGraphNode.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "RigVMEditorAsset.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AbstractSkeleton/SLabelReferencePicker.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Layout/SBox.h"

namespace UE::UAF::ControlRig::Editor::Private
{
	static FUAFLabelBinding* AsLabelBinding(const UScriptStruct* BindingStruct, uint8* BindingMemory)
	{
		check(BindingStruct->IsChildOf(FUAFLabelBinding::StaticStruct()));
		return static_cast<FUAFLabelBinding*>(static_cast<void*>(BindingMemory));
	}
}

void SUAFLabelBindingGraphPin::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	if (const URigVMEdGraphNode* RigNode = Cast<URigVMEdGraphNode>(InGraphPinObj->GetOwningNode()))
	{
		ModelPin = RigNode->GetModelPinFromPinPath(InGraphPinObj->GetName());
	}

	LabelRequiredType = InArgs._LabelRequiredType;

	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

TSharedRef<SWidget> SUAFLabelBindingGraphPin::GetDefaultValueWidget()
{
	using namespace UE::UAF::Editor;

	return SNew(SBox)
	.MinDesiredWidth(150.f)
	.MaxDesiredWidth(400.f)
	[
		SNew(SLabelReferencePicker)
		.LabelReference(this, &SUAFLabelBindingGraphPin::GetLabelReference)
		.LabelRequiredType(LabelRequiredType)
		.OnLabelSelectionChanged(SLabelReferencePicker::FOnLabelSelectionChangedDelegate::CreateSP(this, &SUAFLabelBindingGraphPin::OnLabelSelectionChanged))
		.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
	];
}

const UScriptStruct* SUAFLabelBindingGraphPin::GetBindingStruct() const
{
	return IsValid(ModelPin) ? ModelPin->GetScriptStruct() : nullptr;
}

void SUAFLabelBindingGraphPin::ImportStoredBinding(uint8* InBindingMemory) const
{
	const UScriptStruct* BindingStruct = GetBindingStruct();
	check(BindingStruct);

	const FString DefaultValue = ModelPin->GetDefaultValueStoredByUserInterface();
	if (DefaultValue.IsEmpty())
	{
		return;
	}

	FRigVMPinDefaultValueImportErrorContext ErrorPipe(ELogVerbosity::Verbose);
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogExec, ErrorPipe.GetMaxVerbosity());
	BindingStruct->ImportText(*DefaultValue, InBindingMemory, nullptr, PPF_None, &ErrorPipe, BindingStruct->GetName(), true);
}

FUAFLabelReference SUAFLabelBindingGraphPin::GetLabelReference() const
{
	const UScriptStruct* BindingStruct = GetBindingStruct();
	if (BindingStruct == nullptr)
	{
		return FUAFLabelReference();
	}

	// Cache to avoid reparsing on every paint
	const FString DefaultValue = ModelPin->GetDefaultValueStoredByUserInterface();
	if (BindingStruct == CachedBindingStruct && DefaultValue == CachedDefaultValue)
	{
		return CachedLabelReference;
	}

	FStructOnScope Binding(BindingStruct);
	ImportStoredBinding(Binding.GetStructMemory());

	CachedBindingStruct = BindingStruct;
	CachedDefaultValue = DefaultValue;
	CachedLabelReference = UE::UAF::ControlRig::Editor::Private::AsLabelBinding(BindingStruct, Binding.GetStructMemory())->LabelReference;

	return CachedLabelReference;
}

void SUAFLabelBindingGraphPin::OnLabelSelectionChanged(const FUAFLabelReference& InLabelReference)
{
	const UScriptStruct* BindingStruct = GetBindingStruct();
	if (BindingStruct == nullptr)
	{
		return;
	}

	FStructOnScope Binding(BindingStruct);
	ImportStoredBinding(Binding.GetStructMemory());

	UE::UAF::ControlRig::Editor::Private::AsLabelBinding(BindingStruct, Binding.GetStructMemory())->LabelReference = InLabelReference;

	FString NewDefaultValue;
	BindingStruct->ExportText(NewDefaultValue, Binding.GetStructMemory(), nullptr, nullptr, PPF_None, nullptr);

	if (FRigVMEditorAssetInterfacePtr Asset = IRigVMEditorAssetInterface::GetInterfaceOuter(ModelPin))
	{
		if (URigVMController* Controller = Asset->GetOrCreateController(ModelPin->GetGraph()))
		{
			Controller->SetPinDefaultValue(ModelPin->GetPinPath(), NewDefaultValue, true, true, false, false, true);
		}
	}
}
