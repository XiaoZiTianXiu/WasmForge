// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::UAF
{

// Phase is used as a general ordering constraint on event execution
enum class EScriptEventPhase : uint8
{
	// Before any execution, e.g. for copying data from the game thread
	PreExecute,

	// General execution, e.g. a prephysics event
	Execute,
};

}
