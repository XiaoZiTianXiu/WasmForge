// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE
{
namespace GeometryFlow
{

	struct FCoreNodeRegistration
	{
		// function that registers the core nodes defined in GeometryFlowCore (mostly POD source nodes)
		GEOMETRYFLOWCORE_API static void RegisterNodes();
	};
}
}