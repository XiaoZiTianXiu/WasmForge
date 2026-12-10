// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SGraphPinVariableReference.h"
#include "EditorUtils.h"
#include "K2Node_CallFunction.h"
#include "Variables/SVariablePickerCombo.h"
#include "Variables/VariablePickerArgs.h"
#include "ScopedTransaction.h"
#include "UncookedOnlyUtils.h"
#include "Component/AnimNextComponent.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMCore/RigVMRegistry.h"
#include "RigVMModel/RigVMController.h"
#include "AnimNextExports.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFOutputVariableReference.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "SGraphPinVariableReference"

namespace UE::UAF::Editor
{

void SGraphPinVariableReference::Construct(const FArguments& InArgs, UEdGraphPin* InPin)
{
	Node = InPin->GetOwningNode();

	if (InArgs._FilterType.IsValid())
	{
		FilterType = InArgs._FilterType;
	}
	else
	{
		const FString AllowedType = Node->GetPinMetaData(InPin->GetFName(),"AllowedType");
		FilterType = FAnimNextParamType::FromString(AllowedType);
	}

	bIsContextSensitive = Node->GetPinMetaData(InPin->GetFName(),"ShowAll") != TEXT("true");

	if (UUAFRigVMAsset* Asset = Node->GetTypedOuter<UUAFRigVMAsset>())
	{
		WeakFilterAsset = Asset;
	}

	// The graph pin factory assigns this widget to any FAnimNextVariableReference-derived pin.
	check(CastChecked<UScriptStruct>(InPin->PinType.PinSubCategoryObject.Get())->IsChildOf(FAnimNextVariableReference::StaticStruct()));
	if (URigVMEdGraphNode* RigVMEdGraphNode = Cast<URigVMEdGraphNode>(Node))
	{
		ModelPin = RigVMEdGraphNode->GetModelPinFromPinPath(InPin->GetName());
		ensure(ModelPin);
		RigVMEdGraphNode->GetModel()->OnModified().AddSP(this, &SGraphPinVariableReference::HandleGraphModified);
	}

	SGraphPin::Construct(SGraphPin::FArguments(), InPin);
}

TSharedRef<SWidget> SGraphPinVariableReference::GetDefaultValueWidget()
{
	FVariablePickerArgs Args;

	UpdateCachedData();

	Args.OnVariablePicked = FOnVariablePicked::CreateLambda([this](const FAnimNextSoftVariableReference& InVariableReference, const FAnimNextParamType& InType)
	{
		{
			FScopedTransaction Transaction(LOCTEXT("SelectVariable", "Select Variable"));

			FAnimNextVariableReference Reference = FAnimNextVariableReference(InVariableReference);
			FString ValueAsString;
			{
				FAnimNextVariableReference::StaticStruct()->ExportText(ValueAsString, &Reference, nullptr, nullptr, PPF_None, nullptr);
			}

			if (GraphPinObj)
			{
				GraphPinObj->Modify();
				GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, ValueAsString);
			}
		}

		UpdateCachedData();
	});

	const UScriptStruct* PinStruct = GraphPinObj != nullptr ? Cast<UScriptStruct>(GraphPinObj->PinType.PinSubCategoryObject.Get()) : nullptr;
	const bool bInputVariablesOnly = PinStruct != nullptr && PinStruct->IsChildOf(FUAFInputVariableReference::StaticStruct());
	if (Node && GraphPinObj)
	{
		Args.SetExcludedScopesFromMetadata(Node->GetPinMetaData(GraphPinObj->GetFName(), "ExcludeScope"), bInputVariablesOnly);
	}

	const bool bOutputVariablesOnly = PinStruct != nullptr && PinStruct->IsChildOf(FUAFOutputVariableReference::StaticStruct());

	if (bInputVariablesOnly || bOutputVariablesOnly)
	{
		Args.OnGetIncludeExcludeFilter = FOnGetIncludeExcludeFilter::CreateLambda([bOutputVariablesOnly](EAnimNextExportedVariableFlags& OutFlagInclusionFilter, EAnimNextExportedVariableFlags& OutFlagExclusionFilter)
		{
			OutFlagInclusionFilter = EAnimNextExportedVariableFlags::Declared
				| (bOutputVariablesOnly ? EAnimNextExportedVariableFlags::Output : EAnimNextExportedVariableFlags::Input);
			OutFlagExclusionFilter = EAnimNextExportedVariableFlags::Referenced;
		});
	}
	else if (WeakFilterAsset.Get() != nullptr)
	{
		Args.OnIsContextSensitive = FOnIsContextSensitive::CreateLambda([this]()
		{
			return bIsContextSensitive;
		});
		Args.OnContextSensitivityChanged = FOnContextSensitivityChanged::CreateLambda([this](bool bInIsContextSensitive)
		{
			bIsContextSensitive = bInIsContextSensitive;
		});

		Args.OnGetIncludeExcludeFilter = FOnGetIncludeExcludeFilter::CreateLambda([this](EAnimNextExportedVariableFlags& OutFlagInclusionFilter, EAnimNextExportedVariableFlags& OutFlagExclusionFilter)
		{
			// Input-scope variables are selectable: Get nodes read them, and forbidden Set
			// nodes are caught at compile.
			OutFlagExclusionFilter = EAnimNextExportedVariableFlags::Referenced;

			// If we are context-sensitive and we have an asset, we allow private variable references from that asset
			if (bIsContextSensitive && WeakFilterAsset.Get())
			{
				OutFlagInclusionFilter = EAnimNextExportedVariableFlags::Declared;
			}
			else
			{
				OutFlagInclusionFilter = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public;
			}
		});
	}

	Args.OnFilterVariable = FOnFilterVariable::CreateLambda([this](const FAnimNextSoftVariableReference& InVariableReference)
	{
		const UUAFRigVMAsset* FilterAsset = WeakFilterAsset.Get();
		if (FilterAsset == nullptr || !bIsContextSensitive)
		{
			return EFilterVariableResult::Include;
		}

		const TWeakObjectPtr<const UUAFRigVMAsset> FilterAssets[] = { FilterAsset };
		return IsVariableOwnedByAssets(InVariableReference, FilterAssets) ? EFilterVariableResult::Include : EFilterVariableResult::Exclude;
	});

	if (FilterType.IsValid())
	{
		Args.CompatibleTypes = { FilterType };
	}

	Args.OnFilterVariableType = FOnFilterVariableType::CreateLambda([this](const FAnimNextParamType& InParamType) -> EFilterVariableResult
	{
		if(InParamType.IsValid())
		{
			const FRigVMTemplateArgumentType RigVMType = InParamType.ToRigVMTemplateArgument();
			if(!RigVMType.IsValid() || FRigVMRegistry::Get().GetTypeIndex(RigVMType) == INDEX_NONE)
			{
				return EFilterVariableResult::Exclude;
			}
		}

		if(ModelPin && ModelPin->IsLinked())
		{
			const FAnimNextParamType Type = FAnimNextParamType::FromRigVMTemplateArgument(ModelPin->GetTemplateArgumentType());
			if(!Type.IsValid() || !FParamUtils::GetCompatibility(Type, InParamType).IsCompatibleWithDataLoss())
			{
				return EFilterVariableResult::Exclude;
			}
		}

		return EFilterVariableResult::Include;
	});

	return
		SNew(SBox)
		.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
		[
			SAssignNew(PickerCombo, SVariablePickerCombo)
			.PickerArgs(Args)
			.OnGetVariableReference_Lambda([this]()
			{
				return CachedVariableReference;
			})
			.OnGetVariableType_Lambda([this]()
			{
				return CachedType;
			})
		];
}

void SGraphPinVariableReference::UpdateCachedData()
{
	TStringBuilder<256> DefaultValueBuilder;
	if(ModelPin)
	{
		DefaultValueBuilder.Append(ModelPin->GetDefaultValue());
	}
	else if(GraphPinObj)
	{
		DefaultValueBuilder.Append(GraphPinObj->DefaultValue);
	}

	if(DefaultValueBuilder.Len() > 0)
	{
		FAnimNextVariableReference VariableReference;
		FAnimNextVariableReference::StaticStruct()->ImportText(DefaultValueBuilder.ToString(), &VariableReference, nullptr, PPF_None, nullptr, FAnimNextVariableReference::StaticStruct()->GetName());
		CachedVariableReference = FAnimNextSoftVariableReference(VariableReference);
	}

	if (!CachedVariableReference.IsNone())
	{
		CachedType = UncookedOnly::FUtils::FindVariableType(CachedVariableReference);
	}

	if(PickerCombo.IsValid())
	{
		PickerCombo->RequestRefresh();
	}
}

void SGraphPinVariableReference::HandleGraphModified(ERigVMGraphNotifType InType, URigVMGraph* InGraph, UObject* InSubject)
{
	switch (InType)
	{
	case ERigVMGraphNotifType::PinDefaultValueChanged:
		UpdateCachedData();
		break;
	default:
		break;
	}
}

}

#undef LOCTEXT_NAMESPACE
