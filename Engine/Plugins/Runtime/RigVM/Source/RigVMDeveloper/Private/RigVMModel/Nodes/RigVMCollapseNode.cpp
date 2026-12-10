// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMCollapseNode.h"
#include "RigVMModel/RigVMFunctionLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMCollapseNode)

URigVMCollapseNode::URigVMCollapseNode()
	: URigVMLibraryNode()
{
	NodeColor = FLinearColor::White;
}

FText URigVMCollapseNode::GetToolTipText() const
{
	const FString ToolTipString = GetNodeDescription();
	if(!ToolTipString.IsEmpty())
	{
		return FText::FromString(ToolTipString);
	}
	return Super::GetToolTipText();
}

URigVMFunctionLibrary* URigVMCollapseNode::GetLibrary() const
{
	return Cast<URigVMFunctionLibrary>(GetOuter());
}

bool URigVMCollapseNode::IsPure() const
{
	if (IsGraphFunctionDefinition())
	{
		return FindExecutePin() == nullptr;
	}
	return false;
}

TArray<FRigVMExternalVariable> URigVMCollapseNode::GetExternalVariables() const
{
	TArray<FRigVMExternalVariable> ExternalVariables;
	if (IsGraphFunctionDefinition())
	{
		for (const URigVMPin* Pin : GetPins())
		{
			if (Pin->IsDefinedAsInputVariable())
			{
				FRigVMExternalVariable::MergeExternalVariable(ExternalVariables, Pin->GetInputVariableDescription().ToExternalVariable());
			}
		}
	}
	const TArray<FRigVMExternalVariable> SuperExternalVariables = Super::GetExternalVariables();
	for (const FRigVMExternalVariable& SuperExternalVariable : SuperExternalVariables)
	{
		FRigVMExternalVariable::MergeExternalVariable(ExternalVariables, SuperExternalVariable);
	}
	return ExternalVariables;
}

FString URigVMCollapseNode::GetEditorSubGraphName() const
{
	return FString::Printf(TEXT("%s_SubGraph"), *GetName());
}

FGuid URigVMCollapseNode::FindPinGuid(const URigVMPin* InPin) const
{
	if (URigVMPin* RootPin = InPin->GetRootPin())
	{
		if (const FGuid* Guid = PinNameToGuid.Find(RootPin->GetFName()))
		{
			return *Guid;
		}
	}
	return FGuid();
}

FGuid URigVMCollapseNode::GetArgumentGuidForPin(const URigVMPin* InPin) const
{
	// PinNameToGuid survives RenameExposedPin, so the argument Guid stays stable across renames.
	return FindPinGuid(InPin);
}

FRigVMGraphFunctionIdentifier URigVMCollapseNode::GetFunctionIdentifier() const
{
	// Base fills the stored paths; stamp the owned identity Guid on top (invalid for non-function nodes).
	FRigVMGraphFunctionIdentifier Identifier = Super::GetFunctionIdentifier();
	FRigVMGraphFunctionIdentifier::SetIdentityGuid(Identifier, FunctionGuid);
	return Identifier;
}

void URigVMCollapseNode::BootstrapFunctionGuidIfNeeded()
{
	// Already stamped, or a non-function node which must stay Guid-free.
	if (FunctionGuid.IsValid() || !IsGraphFunctionDefinition())
	{
		return;
	}

	// Same deterministic Guid GetGuid() falls back to, so containers keyed before the stamp still match.
	const FRigVMGraphFunctionIdentifier Identifier = GetFunctionIdentifier();
	FunctionGuid = FGuid::NewDeterministicGuid(Identifier.GetDeterministicGuidSourceString());

	// Dirtying is left to the caller: one MarkPackageDirty covers the whole pass, not every Guid-less asset on open.
}

void URigVMCollapseNode::ReGuidAsDuplicatedFunction(TMap<FGuid, FGuid>& OutFunctionGuidOldToNew, TMap<FGuid, FGuid>& OutArgumentGuidOldToNew, const FString& InDeterministicSeed)
{
	// Only function definitions own a FunctionGuid (valid FunctionGuid <=> function definition).
	if (!IsGraphFunctionDefinition())
	{
		return;
	}

	auto MakeGuid = [&InDeterministicSeed](const FString& InSuffix)
	{
		return InDeterministicSeed.IsEmpty() ? FGuid::NewGuid() : FGuid::NewDeterministicGuid(InDeterministicSeed + InSuffix);
	};

	// Fresh identity for the duplicate; record old->new so the caller re-aims internal refs. Skip invalid old Guids.
	const FGuid OldFunctionGuid = FunctionGuid;
	FunctionGuid = MakeGuid(FString());
	if (OldFunctionGuid.IsValid())
	{
		OutFunctionGuidOldToNew.Add(OldFunctionGuid, FunctionGuid);
	}

	// Fresh per-argument identities, reporting old->new so references can refresh their captured Guids.
	for (TPair<FName, FGuid>& Pair : PinNameToGuid)
	{
		const FGuid OldArgumentGuid = Pair.Value;
		Pair.Value = MakeGuid(TEXT(".") + Pair.Key.ToString());
		if (OldArgumentGuid.IsValid())
		{
			OutArgumentGuidOldToNew.Add(OldArgumentGuid, Pair.Value);
		}
	}
}
