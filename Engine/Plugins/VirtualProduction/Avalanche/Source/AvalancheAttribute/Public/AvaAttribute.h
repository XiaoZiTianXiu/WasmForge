// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "AvaAttribute.generated.h"

/** Attributes are objects that are added to other objects to describe said object */
UCLASS(MinimalAPI, Abstract, EditInlineNew)
class UAvaAttribute : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the display name to use for the attribute */
	virtual FText GetDisplayName() const
	{
		return FText::GetEmpty();
	}
};
