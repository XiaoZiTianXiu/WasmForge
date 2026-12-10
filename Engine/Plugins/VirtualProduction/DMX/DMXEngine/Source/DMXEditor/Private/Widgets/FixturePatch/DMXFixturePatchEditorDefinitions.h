// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


/** Specifications of channels in a universe displayed in UI */
struct FDMXChannelGridSpecs
{
	/** Num Columns in the grid */
	static const int32 NumColumns;

	/** The offset of the Channel ID, from 0 to the first channel ID */
	static const int32 ChannelIDOffset;
};
