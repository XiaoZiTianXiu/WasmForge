// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class UToolMenu;

class FAvaLevelViewportCameraCustomization : public TSharedFromThis<FAvaLevelViewportCameraCustomization>
{
public:
	static const TSharedRef<FAvaLevelViewportCameraCustomization>& Get();

	void Register();

	void Unregister();

protected:
	void ExtendLevelViewportToolbar(UToolMenu* InToolMenu);
};