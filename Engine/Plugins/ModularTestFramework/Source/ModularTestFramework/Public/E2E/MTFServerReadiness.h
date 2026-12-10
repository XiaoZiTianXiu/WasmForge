// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

class UWorld;

namespace UE::MTF::E2E
{
	// Game-thread only. A server worker withholds its listen address while the gate returns false, so a project whose real servers only take clients after their own startup flow keeps MTF clients out until then. Returns the previous gate; nullptr clears it.
	MODULARTESTFRAMEWORK_API TFunction<bool(const UWorld&)> SetServerAcceptingClientsGate(TFunction<bool(const UWorld&)> Gate);

	// Game-thread only. True when no gate is set.
	MODULARTESTFRAMEWORK_API bool IsServerAcceptingClients(const UWorld& World);
}
