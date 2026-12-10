// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTabSpawner.h"

class FAvaSceneSettingsTabSpawner : public FAvaTabSpawner
{
public:
	static FName GetTabID();

	explicit FAvaSceneSettingsTabSpawner(const TSharedRef<IAvaEditor>& InEditor);

	//~ Begin IAvaTabSpawner
	virtual TSharedRef<SWidget> CreateTabBody() override;
	//~ End IAvaTabSpawner
};
