// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CEClonerAttachmentTypes.generated.h"

UENUM()
enum class ECEClonerAttachmentStatus : uint8
{
	/** Item should be removed, no longer valid */
	Invalid,
	/** Item should be updated, changes detected */
	Outdated,
	/** Item is up to date, no changes needed */
	Updated,
	/** Item is being updated at the moment */
	Updating
};