// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

namespace UE::MovieScene
{

class FMovieScenePoseSearchTracksEditorModule : public IModuleInterface
{
	// IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FDelegateHandle StitchAnimationTrackCreateEditorHandle;
	TOptional<UE::Toolset::FToolsetRegistration> StitchMixerToolsetRegistration;
};

}
