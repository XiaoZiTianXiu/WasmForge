// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"

#define UE_API SCENESTATE_API

namespace UE::SceneState
{

/** Describes the versions of scene state */
struct FVersion
{
private:
	FVersion() = delete;

public:
	enum Type : uint8
	{
		PreVersioning = 0,

		/** Added schemas to set rules for scene state blueprints */
		Schema,

		/* ------------------------------------------------------ */
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	UE_API const static FGuid Guid;
};

} // UE::SceneState

#undef UE_API
