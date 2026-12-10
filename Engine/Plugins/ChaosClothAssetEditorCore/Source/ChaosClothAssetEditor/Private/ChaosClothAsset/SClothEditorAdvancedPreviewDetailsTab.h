// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SAdvancedPreviewDetailsTab.h"

#define UE_API CHAOSCLOTHASSETEDITOR_API

// Custom subclass of SAdvancedPreviewDetailsTab that allows invalidating the cached state of the SettingsView when the preview scene changes
class SChaosClothEditorAdvancedPreviewDetailsTab : public SAdvancedPreviewDetailsTab
{
public:

	UE_API SChaosClothEditorAdvancedPreviewDetailsTab();
	UE_API virtual ~SChaosClothEditorAdvancedPreviewDetailsTab() override;

private:

	FDelegateHandle PropertyChangedDelegateHandle;
};

#undef UE_API
