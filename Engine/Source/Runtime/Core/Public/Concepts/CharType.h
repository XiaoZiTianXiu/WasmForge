// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Traits/IsCharType.h"

namespace UE
{
	/**
	 * Concept which describes a character encoding type.
	 */
	template <typename T>
	concept CCharType = TIsCharType_V<T>;
}
