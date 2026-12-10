// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Constraint.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Internationalization/Text.h"

class UClass;
class UTickableTransformConstraint;
struct FSlateBrush;

/** Maps constraint classes and ETransformConstraintType to the icons, display names and configurable defaults the constraints UI shows for them. */
class FConstraintInfo
{
public:
	static const FSlateBrush* GetBrush(uint8 InType);
	static int8 GetType(UClass* InClass);
	/** @return The constraint type's display name (e.g. "Parent") for a constraint class, or empty text if the class is not a known constraint type. */
	static FText GetConstraintTypeDisplayName(UClass* InClass);
	static UTickableTransformConstraint* GetConfigurable(ETransformConstraintType InType);
	static const TArray< UTickableTransformConstraint* >& GetConfigurableConstraints();

private:
	static const TArray< const FSlateBrush* >& GetBrushes();
	static const TMap< UClass*, ETransformConstraintType >& GetConstraintToType();
};
