// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTabSpawner.h"

class FAvaSequencerTabSpawner : public FAvaTabSpawner
{
public:
	static FName GetTabID();

	explicit FAvaSequencerTabSpawner(const TSharedRef<IAvaEditor>& InEditor, FName InTabId, bool bInIsDrawerTab = false);

	//~ Begin IAvaTabSpawner
	virtual TSharedRef<SWidget> CreateTabBody() override;
	//~ End IAvaTabSpawner

	TSharedRef<SWidget> CreateDrawerDockButton(TSharedRef<IAvaEditor> InEditor) const;

private:
	bool bIsDrawerTab;
};
