// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ConstExprUID.h"

namespace UE::UAF
{
	// Identifies an anim node type in a snapshot. Constexpr, so a node names its own type without the
	// reflection system being up, which is what lets a clone factory register during static initialisation.
	using FUAFAnimNodeTypeId = FConstExprUID;
}
