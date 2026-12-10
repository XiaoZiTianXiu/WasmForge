// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintLabelUtils.h"

#include "ConstraintsManager.h"

namespace UE::ControlRigEditor::ConstraintLabelUtils
{
void SplitLabel(const UTickableConstraint* InConstraint, FString& OutParentLabel, FString& OutChildLabel)
{
	const FString Label = InConstraint ? InConstraint->GetLabel() : FString();
	if (!Label.Split(TEXT("|"), &OutParentLabel, &OutChildLabel))
	{
		OutParentLabel = Label;
		OutChildLabel.Reset();
	}
}

FString GetParentLabel(const UTickableConstraint* InConstraint)
{
	FString ParentLabel, ChildLabel;
	SplitLabel(InConstraint, ParentLabel, ChildLabel);
	return ParentLabel;
}

FString GetChildLabel(const UTickableConstraint* InConstraint)
{
	FString ParentLabel, ChildLabel;
	SplitLabel(InConstraint, ParentLabel, ChildLabel);
	return ChildLabel;
}
}
