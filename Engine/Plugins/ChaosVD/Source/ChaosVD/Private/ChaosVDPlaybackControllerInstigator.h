// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Misc/Guid.h"

/** Common interface for any object that alters a ChaosVDPlaybackController */
class IChaosVDPlaybackControllerInstigator
{
public:
	IChaosVDPlaybackControllerInstigator() : ID(FGuid::NewGuid())
	{
	}

	static FGuid InvalidGuid;

	const FGuid& GetInstigatorID() const { return ID;};
private:
	FGuid ID;
};
