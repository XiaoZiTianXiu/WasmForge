// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Features/IModularFeatures.h"
#include "MovieScene3DAttachSectionRecorder.h"
#include "MovieSceneSpawnSectionRecorder.h"
#include "MovieSceneVisibilitySectionRecorder.h"

static const FName MovieSceneSectionRecorderFactoryName("MovieSceneSectionRecorderFactory");

class FSequenceRecorderSectionsModule : public IModuleInterface
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override
	{
		// register built-in recorders
		IModularFeatures::Get().RegisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieScene3DAttachSectionRecorder);
		IModularFeatures::Get().RegisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieSceneSpawnSectionRecorder);
		IModularFeatures::Get().RegisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieSceneVisibilitySectionRecorder);
	}

	virtual void ShutdownModule() override
	{
		IModularFeatures::Get().UnregisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieScene3DAttachSectionRecorder);
		IModularFeatures::Get().UnregisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieSceneSpawnSectionRecorder);
		IModularFeatures::Get().UnregisterModularFeature(MovieSceneSectionRecorderFactoryName, &MovieSceneVisibilitySectionRecorder);
	}

	FMovieScene3DAttachSectionRecorderFactory MovieScene3DAttachSectionRecorder;
	FMovieSceneSpawnSectionRecorderFactory MovieSceneSpawnSectionRecorder;
	FMovieSceneVisibilitySectionRecorderFactory MovieSceneVisibilitySectionRecorder;
};

IMPLEMENT_MODULE(FSequenceRecorderSectionsModule, SequenceRecorderSections)
