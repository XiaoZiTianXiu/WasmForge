// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/UnrealType.h"

class UCameraNode;
class UPackage;
struct FPropertyChangedEvent;

namespace UE::Cameras
{

#if WITH_EDITOR

struct FGameplayCameraAssetBuildEvent
{
	const UPackage* AssetPackage = nullptr;
};

/**
 * Interface for an object that can handle an asset being hot-reloaded at runtime.
 */
class IGameplayCamerasLiveEditListener
{
public:

	virtual ~IGameplayCamerasLiveEditListener() = default;

	/** Called when a camera asset has been (re)built. */
	void PostBuildAsset(const FGameplayCameraAssetBuildEvent& BuildEvent) { OnPostBuildAsset(BuildEvent); }
	/** Called when a camera node's property has been changed. */
	void PostEditChangeProperty(const UCameraNode* InCameraNode, const FPropertyChangedEvent& PropertyChangedEvent) { OnPostEditChangeProperty(InCameraNode, PropertyChangedEvent); }

protected:

	/** Called when a camera asset has been (re)built. */
	virtual void OnPostBuildAsset(const FGameplayCameraAssetBuildEvent& BuildEvent) {}
	/** Called when a camera node's property has been changed. */
	virtual void OnPostEditChangeProperty(const UCameraNode* InCameraNode, const FPropertyChangedEvent& PropertyChangedEvent) {}
};

#endif  // WITH_EDITOR

}  // namespace UE::Cameras

