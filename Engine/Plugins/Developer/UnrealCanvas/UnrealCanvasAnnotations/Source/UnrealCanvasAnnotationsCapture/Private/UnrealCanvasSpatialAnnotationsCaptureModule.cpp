// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationsCaptureModule.h"
#include "UnrealCanvasGBufferCapture.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "ShaderCore.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasSpatialAnnotationsCapture);

#define LOCTEXT_NAMESPACE "FUnrealCanvasSpatialAnnotationsCaptureModule"

void FUnrealCanvasSpatialAnnotationsCaptureModule::StartupModule()
{
	if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealCanvasAnnotations")))
	{
		AddShaderSourceDirectoryMapping(TEXT("/UnrealCanvasAnnotationsCapture"), FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
	}
	else
	{
		UE_LOGF(LogUnrealCanvasSpatialAnnotationsCapture, Error,
			"[UnrealCanvasAnnotationsCapture] UnrealCanvasAnnotations plugin not found by IPluginManager — /UnrealCanvasAnnotationsCapture shader directory could not be mounted. Capture shaders will fail to compile.");
	}
}

void FUnrealCanvasSpatialAnnotationsCaptureModule::ShutdownModule()
{
	FUnrealCanvasGBufferCapture::ReleaseOfflineStatics();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealCanvasSpatialAnnotationsCaptureModule, UnrealCanvasAnnotationsCapture)
