// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/NameTypes.h"

namespace UE::Editor::DataStorage::ActorCompatibility
{
	/** Name of the table that holds actor rows. */
	inline const FName StandardActorTableName = "Editor_StandardActorTable";

	/** Name of the table that holds actor component rows. */
	inline const FName ActorComponentTableName = "Editor_ActorComponentTable";
}
