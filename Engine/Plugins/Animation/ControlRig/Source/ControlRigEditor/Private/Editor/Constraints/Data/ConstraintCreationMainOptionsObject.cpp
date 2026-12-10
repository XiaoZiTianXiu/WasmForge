// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintCreationMainOptionsObject.h"

#include "UObject/UnrealType.h"

namespace UE::ControlRigEditor::OptionsDetail
{
/** Whether any property in the changed chain is the named member of FControlRig_ConstraintCreationMainOptions. */
static bool ChainContainsMember(const FPropertyChangedChainEvent& InEvent, const FName InMemberName)
{
	for (const auto* Node = InEvent.PropertyChain.GetHead(); Node; Node = Node->GetNextNode())
	{
		const FProperty* Property = Node->GetValue();
		if (Property && Property->GetFName() == InMemberName)
		{
			return true;
		}
	}
	return false;
}
}

FName UControlRig_ConstraintCreationMainOptionsObject::GetOptionsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UControlRig_ConstraintCreationMainOptionsObject, Options);
}

void UControlRig_ConstraintCreationMainOptionsObject::SetParent(FControlRig_Constrainable InParent)
{
	// The parent wins: pull it out of the children so it is never both parent and child.
	TArray<FControlRig_Constrainable> NewChildren = Options.Child.Constrainables;
	NewChildren.Remove(InParent);
	SetChildrenAndParent(MoveTemp(NewChildren), MoveTemp(InParent));
}

void UControlRig_ConstraintCreationMainOptionsObject::SetChildren(TArray<FControlRig_Constrainable> InChildren)
{
	// The children win: the cleanse in SetChildrenAndParent clears the parent if it appears among them.
	SetChildrenAndParent(MoveTemp(InChildren), Options.Parent);
}

void UControlRig_ConstraintCreationMainOptionsObject::SetChildrenAndParent(TArray<FControlRig_Constrainable> InChildren, FControlRig_Constrainable InParent)
{
	if (InChildren.Contains(InParent))
	{
		InParent = FControlRig_Constrainable();
	}

	const bool bChildrenChanged = Options.Child.Constrainables != InChildren;
	const bool bParentChanged = Options.Parent != InParent;

	Options.Child.Constrainables = MoveTemp(InChildren);
	Options.Parent = MoveTemp(InParent);

	if (bChildrenChanged)
	{
		OnChildrenChangedDelegate.Broadcast();
	}
	if (bParentChanged)
	{
		OnParentChangedDelegate.Broadcast();
	}
}

void UControlRig_ConstraintCreationMainOptionsObject::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintCreationMainOptions, Type))
	{
		OnConstraintTypeEditedDelegate.Broadcast();
	}
}

void UControlRig_ConstraintCreationMainOptionsObject::PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	if (UE::ControlRigEditor::OptionsDetail::ChainContainsMember(PropertyChangedEvent, GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintCreationMainOptions, Child)))
	{
		OnChildrenChangedDelegate.Broadcast();
	}

	if (UE::ControlRigEditor::OptionsDetail::ChainContainsMember(PropertyChangedEvent, GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintCreationMainOptions, Parent)))
	{
		OnParentChangedDelegate.Broadcast();
	}
}
