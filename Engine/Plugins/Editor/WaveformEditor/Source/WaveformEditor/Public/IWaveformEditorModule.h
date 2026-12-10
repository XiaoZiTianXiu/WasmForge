// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

class IWaveformEditorInstantiator;

class IWaveformEditorModule : public IModuleInterface
{
	/** Registers waveform editor asset actions. */
	virtual void RegisterContentBrowserExtensions(IWaveformEditorInstantiator* Instantiator) = 0;
};
