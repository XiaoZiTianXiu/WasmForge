// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class UTickableConstraint;

namespace UE::ControlRigEditor::ConstraintLabelUtils
{
	/** Splits the constraint's label ("Parent|Child") into its two sides; the whole label becomes the parent if there is no delimiter. */
	void SplitLabel(const UTickableConstraint* InConstraint, FString& OutParentLabel, FString& OutChildLabel);

	/** The parent (constraining) side of the constraint's label. */
	FString GetParentLabel(const UTickableConstraint* InConstraint);

	/** The child (constrained) side of the constraint's label. */
	FString GetChildLabel(const UTickableConstraint* InConstraint);
}
