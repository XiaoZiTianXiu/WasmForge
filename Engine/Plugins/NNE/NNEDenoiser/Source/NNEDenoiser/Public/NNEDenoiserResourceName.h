// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NNEDenoiserResourceName.generated.h"

/** An enum to represent resource names used for input and output mapping */
UENUM()
enum class EResourceName : uint8
{
	Color,
	Albedo,
	Normal,
	Flow,
	Output
};