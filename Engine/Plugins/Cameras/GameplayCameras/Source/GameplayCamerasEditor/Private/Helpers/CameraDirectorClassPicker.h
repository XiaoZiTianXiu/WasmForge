// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SubclassOf.h"

class UCameraDirector;

namespace UE::Cameras
{

class FCameraDirectorClassPicker
{
public:

	FCameraDirectorClassPicker();

	void AddCommonCameraDirector(TSubclassOf<UCameraDirector> InClass);
	void ResetCommonCameraDirectors();

	bool PickCameraDirectorClass(TSubclassOf<UCameraDirector>& OutChosenClass);

private:

	TArray<TSubclassOf<UCameraDirector>> CommonCameraDirectorClasses;
};

}  // namespace UE::Cameras

