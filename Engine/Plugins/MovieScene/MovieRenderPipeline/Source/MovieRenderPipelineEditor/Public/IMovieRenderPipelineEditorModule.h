// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/**
 * Public module interface for the Movie Render Pipeline module
 */
class IMovieRenderPipelineEditorModule : public IModuleInterface
{
public:
	/** The tab name for the movie render queue editor tab */
	static FName MoviePipelineQueueTabName;

	/** The default label for the movie render queue editor tab. */
	static FText MoviePipelineQueueTabLabel;

	/** The tab name for the movie render config editor tab */
	static FName MoviePipelineConfigEditorTabName;

	/** The default label for the movie render config editor tab. */
	static FText MoviePipelineConfigEditorTabLabel;
};
