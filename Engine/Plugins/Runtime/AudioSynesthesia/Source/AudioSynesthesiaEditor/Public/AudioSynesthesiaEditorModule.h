// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleInterface.h"

AUDIOSYNESTHESIAEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogAudioSynesthesiaEditor, Log, All);

extern const FName AudioSynesthesiaEditorAppIdentifier;

/** audio analyzer editor module interface */
class IAudioSynesthesiaEditorModule :	public IModuleInterface
{
public:
	/** Registers audio analyzer asset actions. */
	virtual void RegisterAssetActions() = 0;
};
