// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::UAF
{

enum class ETaskRunLocation : int32
{
	// Run the task before the specified task
	Before,

	// Run the task after the specified task
	After,
};

}