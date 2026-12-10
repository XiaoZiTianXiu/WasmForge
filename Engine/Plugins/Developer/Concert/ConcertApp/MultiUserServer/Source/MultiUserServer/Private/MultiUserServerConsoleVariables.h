// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

namespace UE::MultiUserServer::ConsoleVariables
{
	/** When a user requests to delete any activity, log the dependency graph (in GraphViz format) */
	extern TAutoConsoleVariable<bool> CVarLogActivityDependencyGraphOnDelete;
}
