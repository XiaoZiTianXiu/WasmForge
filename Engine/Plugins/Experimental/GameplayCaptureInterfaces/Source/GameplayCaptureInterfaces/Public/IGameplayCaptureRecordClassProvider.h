// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Features/IModularFeature.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPtr.h"

class AActor;

/**
 * Modular feature: lets a game plugin contribute the actor classes that the Gameplay Capture Tools
 * recorder should record, without GameplayCaptureTools taking any game-specific dependency.
 *
 * GameplayCaptureTools collects classes from every registered provider.
 */
class IGameplayCaptureRecordClassProvider : public IModularFeature
{
public:
	virtual ~IGameplayCaptureRecordClassProvider() = default;

	/** Stable name used to register and look up this modular feature. */
	static FName GetFeatureName()
	{
		static const FName Name("GameplayCaptureRecordClassProvider");
		return Name;
	}

	/** Append the actor classes that this provider wants to be included in gameplay capture recordings. */
	virtual void GetClassesToInclude(TArray<TSoftClassPtr<AActor>>& OutClasses) const = 0;

	/** Append the actor classes that this provider wants to be excluded from gameplay capture recordings. */
	virtual void GetClassesToExclude(TArray<TSoftClassPtr<AActor>>& OutClasses) const { }
};
