// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AttenuatedComponentVisualizer.h"
#include "MediaSoundComponent.h"


/**
 * Visualizer for media sound components.
 */
class FMediaSoundComponentVisualizer
	: public TAttenuatedComponentVisualizer<UMediaSoundComponent>
{
private:

	virtual bool IsVisualizerEnabled(const FEngineShowFlags& ShowFlags) const override
	{
		return ShowFlags.AudioRadius;
	}
};
