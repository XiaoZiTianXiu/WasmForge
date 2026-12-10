// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

struct FSoftObjectPath;

namespace UE::Editor
{
	/**
	 * Shows an asset, or an object inside one, to the user, without loading an asset just to reveal it.
	 * An asset is revealed in the Content Browser. So is a map, for anything inside it, because opening a map reloads
	 * the level without asking to save it. Anything inside another asset opens that asset's editor, and a Blueprint
	 * graph or node is also focused, as a Find in Blueprints result is.
	 * @param ObjectPath The object to show. Redirected paths are followed.
	 * @param OutFailureReason If set, receives why the object was not shown.
	 * @return False if no asset was found at the path, if the asset's editor could not be opened, or if it opened but the
	 * object was not found in it.
	 */
	UNREALED_API bool ShowObject(const FSoftObjectPath& ObjectPath, FString* OutFailureReason = nullptr);
}
