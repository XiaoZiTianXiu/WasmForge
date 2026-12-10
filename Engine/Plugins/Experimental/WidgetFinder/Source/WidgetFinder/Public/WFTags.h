// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

namespace UE::WidgetFinder
{
	/**
	 * Any widget carrying a SlateCore FTagMetaData with this name, and its subtree, is excluded from the
	 * finder. Namespaced so it only matches our own opt-out, unlike the engine's
	 * FInvisibleToWidgetReflectorMetaData, which also hides designer and game-overlay subtrees worth
	 * capturing.
	 */
	inline const FLazyName IgnoreWidgetTreeTag = "WidgetFinder.IgnoreWidgetTree";
}
