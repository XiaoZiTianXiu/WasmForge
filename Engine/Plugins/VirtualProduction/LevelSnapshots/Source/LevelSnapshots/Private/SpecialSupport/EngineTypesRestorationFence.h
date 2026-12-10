// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LevelSnapshotsModule.h"

namespace UE::LevelSnapshots::Private::EngineTypesRestorationFence
{
	/** Adds support for special cases for misc engine types */
	void RegisterSpecialEngineTypeSupport(FLevelSnapshotsModule& Module);
};
