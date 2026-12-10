// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/K2Node_UAFComponentGetVariable.h"

#include "AnimNextRigVMAsset.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "K2Node_Literal.h"
#include "KismetCompiler.h"
#include "UncookedOnlyUtils.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Component/AnimNextComponent.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "Logging/TokenizedMessage.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/VariableScopeInputFixer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(K2Node_UAFComponentGetVariable)

#define LOCTEXT_NAMESPACE "K2Node_UAFComponentGetVariable"

UK2Node_UAFComponentGetVariable::UK2Node_UAFComponentGetVariable()
{
	FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UUAFComponent, BlueprintGetVariableReference), UUAFComponent::StaticClass());
}

void UK2Node_UAFComponentGetVariable::ReconstructNode()
{
	Super::ReconstructNode();

	// A linked Value pin keeps its type, so a variable type change reports a compile error instead of dropping links.
	const FEdGraphPinType PreviousCachedPinType = CachedPinType;
	const bool bUpgraded = UpgradeLegacyVariablePin();
	UEdGraphPin* ValuePin = FindPinChecked(TEXT("Value"));
	if (bUpgraded || !UE::UAF::UncookedOnly::FUtils::IsPinLinkedIncludingSubPins(ValuePin))
	{
		CachePinType();
	}

	// PostReconstructNode resets an unlinked custom-structure pin to wildcard, also when its sub-pins carry the links. The sub-pins
	// were split from the previous cached type, so they stay valid while that type is unchanged: the parent gets the type back and
	// keeps them. A changed type falls through to PropagateCachedTypeToPin, which recombines before retyping.
	if (ValuePin->SubPins.Num() > 0 && !CachedPinType.PinCategory.IsNone() && CachedPinType == PreviousCachedPinType)
	{
		ValuePin->PinType = CachedPinType;
	}

	PropagateCachedTypeToPin();
}

bool UK2Node_UAFComponentGetVariable::UpgradeLegacyVariablePin()
{
	return UE::UAF::UncookedOnly::FUtils::TryUpgradeLegacyVariableReferencePin(this, TEXT("Variable"));
}

void UK2Node_UAFComponentGetVariable::ValidateVariableScope(const FAnimNextVariableReference& InVariable, FCompilerResultsLog& MessageLog) const
{
	// The lookup resolves any scope, so check Input scope explicitly.
	if (!UE::UAF::UncookedOnly::FUtils::IsInputScopeVariable(InVariable))
	{
		const TSharedRef<FTokenizedMessage> Message = MessageLog.Error(*FString::Printf(TEXT("@@ variable '%s' is not Input scope. Only Input-scope variables can be read through the UAF component; change its scope to Input, or remove this node."), *InVariable.GetName().ToString()), this);
		UE::UAF::UncookedOnly::FVariableScopeInputFixer::AddFixToken(Message, InVariable);
	}
}

void UK2Node_UAFComponentGetVariable::PinDefaultValueChanged(UEdGraphPin* Pin)
{
	Super::PinDefaultValueChanged(Pin);

	if (Pin == FindPinChecked(TEXT("Variable")))
	{
		// An explicit pick: the variable's declared type is what the user asked for, type object or not.
		CachePinType(/*bInKeepResolvedTypeObject=*/false);
		PropagateCachedTypeToPin();
	}
}

void UK2Node_UAFComponentGetVariable::CachePinType(bool bInKeepResolvedTypeObject)
{
	// Cache the pin type if it has been set as a literal type via default value
	UEdGraphPin* VariablePin = FindPinChecked(TEXT("Variable"));
	if (VariablePin->LinkedTo.Num() == 0)
	{
		FAnimNextVariableReference VariableReference;
		FAnimNextVariableReference::StaticStruct()->ImportText(*VariablePin->DefaultValue, &VariableReference, nullptr, PPF_None, nullptr, FAnimNextVariableReference::StaticStruct()->GetName());
		if (VariableReference.IsValid())
		{
			FAnimNextParamType Type = UE::UAF::UncookedOnly::FUtils::FindVariableType(VariableReference);
			if (Type.IsValid())
			{
				const FEdGraphPinType NewPinType = UE::UAF::UncookedOnly::FUtils::GetPinTypeFromParamType(Type);

				// A type object that has not resolved yet (module loading, mid-recompile) derives as the same category with no object; never
				// let that transient replace a cached type that knows its object, or the next save persists the degraded type. Seen on an
				// isolated copy (source plugin disabled): the enum-typed Value pin of a copied node came back as a plain Byte.
				const bool bDropsTypeObject =
					bInKeepResolvedTypeObject &&
					NewPinType.PinSubCategoryObject.Get() == nullptr &&
					CachedPinType.PinSubCategoryObject.Get() != nullptr &&
					NewPinType.PinCategory == CachedPinType.PinCategory;
				if (!bDropsTypeObject)
				{
					CachedPinType = NewPinType;
				}
			}
		}
	}
}

void UK2Node_UAFComponentGetVariable::PropagateCachedTypeToPin()
{
	// Find the value of the variable pin
	UEdGraphPin* VariablePin = FindPinChecked(TEXT("Variable"));
	UEdGraphPin* ValuePin = FindPinChecked(TEXT("Value"));

	if (!CachedPinType.PinCategory.IsNone() && ValuePin->PinType != CachedPinType)
	{
		UE::UAF::UncookedOnly::FUtils::SetPinTypeRecombiningSplitPins(ValuePin, CachedPinType);
	}
	
	if (!CachedPinType.PinCategory.IsNone() && VariablePin->LinkedTo.Num() == 0 && ValuePin->LinkedTo.Num() == 0)
	{
		if (!ValuePin->GetSchema()->IsCurrentPinDefaultValid(ValuePin).IsEmpty())
		{
			ValuePin->GetSchema()->ResetPinToAutogeneratedDefaultValue(ValuePin);
		}
		GetGraph()->NotifyNodeChanged(this);

		UBlueprint* Blueprint = GetBlueprint();
		if (!Blueprint->bBeingCompiled)
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		}
	}
}

void UK2Node_UAFComponentGetVariable::ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const
{
	Super::ValidateNodeDuringCompilation(MessageLog);

	const UK2Node* SourceNode = Cast<UK2Node>(MessageLog.FindSourceObject(this));
	if (SourceNode == nullptr)
	{
		return;
	}
	
	UEdGraphPin* VariablePin = SourceNode->FindPinChecked(TEXT("Variable"));
	UEdGraphPin* ValuePin = SourceNode->FindPinChecked(TEXT("Value"));

	const FAnimNextVariableReference VariableReference = UE::UAF::UncookedOnly::FUtils::ParseVariableReferenceFromPin(VariablePin);
	if (VariableReference.IsValid())
	{
		ValidateVariableScope(VariableReference, MessageLog);

		const FAnimNextParamType Type = UE::UAF::UncookedOnly::FUtils::FindVariableType(VariableReference);				// The variable from the UAF Module
		const FAnimNextParamType PinType = UE::UAF::UncookedOnly::FUtils::GetParamTypeFromPinType(ValuePin->PinType);	// The variable from BP pin
		const UE::UAF::FParamCompatibility Compatibility = UE::UAF::FParamUtils::GetCompatibility(Type, PinType);
		if (Compatibility == UE::UAF::EParamCompatibility::Incompatible || Compatibility == UE::UAF::EParamCompatibility::Incompatible_DataLoss)
		{
			MessageLog.Error(*FString::Printf(TEXT("@@ mismatched type, setting '%s' type, but variable is '%s' type"), *PinType.ToString(), *Type.ToString()), this);
		}
	}
	else if (VariableReference.IsNone())
	{
		MessageLog.Error(TEXT("@@ variable reference not set"), this);
	}
	else
	{
		MessageLog.Error(*FString::Printf(TEXT("@@ variable reference '%s' was not found in '%s'"), *VariableReference.GetName().ToString(), VariableReference.GetObject() ? *VariableReference.GetObject()->GetPathName() : TEXT("None")), this);
	}
}

void UK2Node_UAFComponentGetVariable::GetMenuActions(FBlueprintActionDatabaseRegistrar& InActionRegistrar) const
{
	const UClass* ActionKey = GetClass();
	if (InActionRegistrar.IsOpenForRegistration(ActionKey))
	{
		UBlueprintNodeSpawner* NodeSpawner = UBlueprintNodeSpawner::Create(GetClass());
		check(NodeSpawner != nullptr);

		InActionRegistrar.AddBlueprintAction(ActionKey, NodeSpawner);
	}
}

void UK2Node_UAFComponentGetVariable::PreloadRequiredAssets()
{
	Super::PreloadRequiredAssets();
	UE::UAF::UncookedOnly::FUtils::PreloadVariableReferenceAssets(FindPinChecked(TEXT("Variable")));
}

#undef LOCTEXT_NAMESPACE
