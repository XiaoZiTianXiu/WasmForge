// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "ToolsetCore/ToolsetRegistration.h"

class FMovieSceneAnimMixerScriptingModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TOptional<UE::Toolset::FToolsetRegistration> RootMotionToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> TrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> LayerToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> TransitionToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> DecorationToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> TargetToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> BakeToolsetRegistration;

	/** Handle for the SequencerScripting custom-channels callback registered in StartupModule. */
	FGuid CustomChannelsHandle;
};
