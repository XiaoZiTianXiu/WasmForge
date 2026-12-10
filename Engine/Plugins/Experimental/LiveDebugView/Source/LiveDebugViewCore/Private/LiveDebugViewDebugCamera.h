// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class APlayerController;
class UPlayer;
class UWorld;

namespace UE::LiveDebugView
{

/**
 * Scoped: gives a controller its local player back from the debug camera, so its server RPCs aren't dropped for lack
 * of a net connection. Does nothing when the debug camera isn't on.
 */
class FScopedDebugCameraOwner
{
public:
	explicit FScopedDebugCameraOwner(APlayerController* InController);
	~FScopedDebugCameraOwner();

	FScopedDebugCameraOwner(const FScopedDebugCameraOwner&) = delete;
	FScopedDebugCameraOwner& operator=(const FScopedDebugCameraOwner&) = delete;

private:
	APlayerController* Controller = nullptr;
	UPlayer* RestoredPlayer = nullptr;
};

/** The controller the world's first local player is using now (the debug camera's while it's on). */
APlayerController* GetActiveLocalController(UWorld& World);

} // namespace UE::LiveDebugView
