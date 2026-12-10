// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"


class USoundWave;
class IWaveformEditorInstantiator
{
public:
	virtual void ExtendContentBrowserSelectionMenu() = 0;
	virtual void RegisterAsSoundwaveEditor() = 0;

private:
	virtual void CreateWaveformEditor(TArray<USoundWave*> SoundWavesToEdit) = 0;
};