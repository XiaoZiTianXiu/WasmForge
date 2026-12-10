// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
struct FObjectPostCDOCompiledContext
{
	/** True if the Blueprint is currently being regenerated for the first time after being loaded (aka, compile-on-load) */
	bool bIsRegeneratingOnLoad = false;
	/** True if this notification was from a 'skeleton-only' compile */
	bool bIsSkeletonOnly = false;
};
#endif
