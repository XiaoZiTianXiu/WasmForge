// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RCFieldGroupType.generated.h"

/** Types of remote control field groups */
UENUM()
enum class ERCFieldGroupType : uint8
{
	/** No Grouping. Will be shown as a flat list */
	None,

	/** Fields with same property id are grouped together */
	PropertyId,

	/** Fields with same owner are grouped together */
	Owner,
};

ENUM_CLASS_FLAGS(ERCFieldGroupType)

