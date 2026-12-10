// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreGlobals.h"
#include "Modules/ModuleManager.h"
#include "Recording/EditorViewportRegistry.h"
#include "Recording/SceneCaptureRecorder.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "SceneCaptureToolset.h"
#include "SceneCaptureToolsetValidation.h"

class FSceneCaptureToolsetModule : public IModuleInterface
{
	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}

	virtual void StartupModule() override
	{
		UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().Initialize();
#if WITH_EDITOR
		if (GIsEditor && !IsRunningCommandlet())
		{
			UE::SceneCaptureToolset::Recording::StartTrackingEditorViewportInteraction();
		}
#endif
		UToolsetRegistry::RegisterToolsetClass(USceneCaptureToolset::StaticClass());

		UE::SceneCaptureToolset::ValidateSfgVisualizeFlagNames();
	}

	virtual void ShutdownModule() override
	{
		UToolsetRegistry::UnregisterToolsetClass(USceneCaptureToolset::StaticClass());
#if WITH_EDITOR
		UE::SceneCaptureToolset::Recording::StopTrackingEditorViewportInteraction();
#endif
		UE::SceneCaptureToolset::Recording::FSceneCaptureRecorder::Get().Shutdown();
	}
};

IMPLEMENT_MODULE(FSceneCaptureToolsetModule, SceneCaptureToolset)
