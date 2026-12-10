// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasViewersModule.h"

#include "UnrealCanvasImagePreviewFactory.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasSceneContent.h"
#include "UnrealCanvasScenePreviewFactory.h"
#include "UnrealCanvasTextPreviewFactory.h"
#include "UnrealCanvasMediaPreviewFactory.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasViewers);

#define LOCTEXT_NAMESPACE "FUnrealCanvasViewersModule"

void FUnrealCanvasViewersModule::StartupModule()
{
	// Publish the registry so consumers can resolve it without linking any particular viewer.
	FUnrealCanvasPreviewWidgetRegistry& Registry = FUnrealCanvasPreviewWidgetRegistry::Get();

	// Viewers register themselves here, not at their call sites. The graph editor asks the registry
	// what can show a result and never learns that an image viewer exists -- which is what lets mesh,
	// splat and video viewers arrive later, from this module or from UnrealCanvasBridge, with no change to
	// the editor.
	Registry.RegisterFactory(MakeShared<FUnrealCanvasImagePreviewFactory>());

	// Timed media -- video and audio -- decides for itself whether it can help, by asking the media
	// framework at request time. So registering it unconditionally is correct even in a build with no
	// media plugins enabled: it declines, and the node reports the missing viewer by extension.
	Registry.RegisterFactory(MakeShared<FUnrealCanvasMediaPreviewFactory>());

	// The 3D path is two registries, on purpose. This one answers "can something show a `.glb`" and is
	// keyed on the conversion cache's kinds; the other answers "what shows a USkeletalMesh" and is keyed
	// on the asset class. They are separate because they are separate questions -- adding a way to
	// convert a file and adding a way to display a class are independent changes -- and because only the
	// second one can be answered before the import has run.
	UnrealCanvasSceneContent::RegisterBuiltInHandlers();
	Registry.RegisterFactory(MakeShared<FUnrealCanvasScenePreviewFactory>());

	// Text is registered last and at a negative priority, so a result that carries both a file and the
	// prompt that produced it shows the picture. Order of registration is not what decides that --
	// priority is -- but keeping the two consistent means a reader does not have to check.
	Registry.RegisterFactory(MakeShared<FUnrealCanvasTextPreviewFactory>());
}

void FUnrealCanvasViewersModule::ShutdownModule()
{
	FUnrealCanvasPreviewWidgetRegistry& Registry = FUnrealCanvasPreviewWidgetRegistry::Get();
	Registry.UnregisterFactory(FUnrealCanvasImagePreviewFactory::StaticFactoryName());
	Registry.UnregisterFactory(FUnrealCanvasMediaPreviewFactory::StaticFactoryName());
	Registry.UnregisterFactory(FUnrealCanvasScenePreviewFactory::StaticFactoryName());
	Registry.UnregisterFactory(FUnrealCanvasTextPreviewFactory::StaticFactoryName());
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealCanvasViewersModule, UnrealCanvasViewers)
