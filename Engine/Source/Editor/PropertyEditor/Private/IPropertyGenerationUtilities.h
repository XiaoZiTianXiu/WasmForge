// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyEditorDelegates.h"

/** Defines internal utilities for generating property layouts. */
class IPropertyGenerationUtilities
{
public:
	virtual ~IPropertyGenerationUtilities() = default;

	/** Gets the instance type customization map for the details implementation providing this utilities object. */
	virtual const FCustomPropertyTypeLayoutMap& GetInstancedPropertyTypeLayoutMap() const = 0;

	/** Rebuilds the details tree nodes for the details implementation providing this utilities object. */
	virtual void RebuildTreeNodes() = 0;
};
