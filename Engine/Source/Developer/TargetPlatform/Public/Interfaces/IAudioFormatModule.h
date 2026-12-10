// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class IAudioFormat;

/**
 * Interface for audio format modules.
 */
class IAudioFormatModule
	: public IModuleInterface
{
public:

	/**
	 * Gets the audio format.
	 *
	 * @return The audio format interface.
	 */
	virtual IAudioFormat* GetAudioFormat() = 0;

public:

	/** Virtual destructor. */
	~IAudioFormatModule() = default;
};
