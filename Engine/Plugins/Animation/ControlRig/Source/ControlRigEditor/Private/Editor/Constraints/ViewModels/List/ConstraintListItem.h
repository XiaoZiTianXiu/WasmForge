// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConstraintsManager.h"
#include "Editor/Constraints/Views/ConstraintLabelUtils.h"
#include "Templates/SharedPointer.h"
#include "Transform/TransformConstraint.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::ControlRigEditor
{
/**
 * Item displayed by the constraints list view. Wraps a single active constraint along with its
 * transform type so rows can be generated without touching the constraints manager directly.
 */
class FConstraintListItem
{
public:
	static TSharedRef<FConstraintListItem> Make(
		UTickableConstraint* InConstraint,
		ETransformConstraintType InType)
	{
		return MakeShareable(new FConstraintListItem(InConstraint, InType));
	}

	TWeakObjectPtr<UTickableConstraint> Constraint = nullptr;
	ETransformConstraintType Type = ETransformConstraintType::Parent;
	
	bool IsActive() const
	{
		UTickableConstraint* ConstraintPin = Constraint.Get();
		return ConstraintPin && ConstraintPin->Active;
	}

	/** Whether this constraint is a static (non-animated) constraint owned by the level's constraints manager. */
	bool IsStaticConstraint() const;

	FName GetName() const
	{
		if (Constraint.IsValid())
		{
			return Constraint->GetFName();
		}
		return NAME_None;
	}

	FString GetLabel() const
	{
		if (Constraint.IsValid())
		{
			return Constraint->GetLabel();
		}
		return FString();
	}

	/** The parent (constraining) side of the label. */
	FString GetParentLabel() const
	{
		return ConstraintLabelUtils::GetParentLabel(Constraint.Get());
	}

	/** The child (constrained) side of the label. */
	FString GetChildLabel() const
	{
		return ConstraintLabelUtils::GetChildLabel(Constraint.Get());
	}

private:
	FConstraintListItem(UTickableConstraint* InConstraint, ETransformConstraintType InType)
		: Constraint(InConstraint)
		, Type(InType)
	{}
	FConstraintListItem() = default;
};
}