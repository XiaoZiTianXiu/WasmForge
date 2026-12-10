// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

namespace UE::LevelSnapshots::Foliage::Private
{
	/**
	 * Foliage data saved before 5.2 was saved in a bad format which may cause a crash. It is safe to enable this if either:
	 *	1. All foliage were assets (possible / conceivable)
	 *	2. All foliage were subobjects (possible / conceivable)
	 *	3. First assets were added, then subobjects subobjects (unlikely)
	 *	Subobject = add by drag-droping static mesh, asset = drag-drop UFoliageType asset
	 */
	extern TAutoConsoleVariable<bool> CVarAllowFoliageDataPre5dot1;
}
