// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::UAF
{

// Dependency type passed to AddDependency in FSystemReference/FUAFWeakSystemReference etc.
enum class ESystemDependency : uint8
{
	// Dependency runs before the specified event
	Prerequisite,
	// Dependency runs after the specified event
	Subsequent
};

}