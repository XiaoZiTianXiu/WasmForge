// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UniquePtr.h"

// The following works in the header, make sure that you include 'HAL/IConsoleManager.h' in the cpp!
struct IConsoleCommand;

struct FConsoleCommandUnregister
{
	void operator()(IConsoleCommand* ConsoleCommandPtr) const;
};

/** Experimental wrapper around a registered IConsoleCommand */
using FConsoleCommandPtr = TUniquePtr<IConsoleCommand, FConsoleCommandUnregister>;
