// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/Guid.h"

struct FDynamicMaterialModelEditorOnlyDataVersion
{
private:
	FDynamicMaterialModelEditorOnlyDataVersion() = delete;

public:
	enum Type : uint8
	{
		PreVersioning = 0,

		/** When the global variables were added and a couple were renamed. */
		GlobalValueRename,

		/** When usage and material flags were added. */
		FlagsAdded,

		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	static const FGuid GUID;
};
