// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"

namespace FGameplayCamerasCustomVersion
{
	enum Type
	{
		BeforeCustomVersionWasAdded = 0,
		AddLensNodeParameterFlags = 1,

		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	const FGuid GUID(0x8BCB8CA9, 0x642B497C, 0xAB759854, 0x44875CE1);
}

