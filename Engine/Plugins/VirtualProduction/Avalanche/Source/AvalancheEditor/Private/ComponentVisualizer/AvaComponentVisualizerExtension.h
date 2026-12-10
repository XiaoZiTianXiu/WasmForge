// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaEditorExtension.h"

class UAvaViewportSettings;

class FAvaComponentVisualizerExtension : public FAvaEditorExtension
{
public:
	UE_AVA_INHERITS(FAvaComponentVisualizerExtension, FAvaEditorExtension);

	virtual ~FAvaComponentVisualizerExtension() override;

	//~ Begin IAvaEditorExtension
	virtual void Activate() override;
	virtual void Deactivate() override;
	virtual void NotifyOnSelectionChanged(const FAvaEditorSelection& InSelection) override;
	//~ End IAvaEditorExtension

protected:
	void OnViewportSettingsChanged(const UAvaViewportSettings* InSettings, FName InSetting);
};
