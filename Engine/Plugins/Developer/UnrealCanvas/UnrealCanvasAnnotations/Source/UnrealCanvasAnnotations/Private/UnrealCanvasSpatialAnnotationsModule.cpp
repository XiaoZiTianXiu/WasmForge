// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationsModule.h"
#include "IUniversalObjectLocatorModule.h"
#include "Modules/ModuleManager.h"
#include "UnrealCanvasAnnotationSpawnableLocatorFragment.h"

void FUnrealCanvasSpatialAnnotationsModule::StartupModule()
{
	UE::UniversalObjectLocator::IUniversalObjectLocatorModule& LocatorModule = FModuleManager::LoadModuleChecked<UE::UniversalObjectLocator::IUniversalObjectLocatorModule>("UniversalObjectLocator");

	UE::UniversalObjectLocator::FFragmentTypeParameters Parameters("unrealcanvasspawnable", NSLOCTEXT("UnrealCanvasAnnotations", "SpawnableLocatorFragment", "Sequence Spawnable"));
	Parameters.PrimaryEditorType = FUnrealCanvasAnnotationSpawnableLocatorFragment::GetPrimaryEditorType();

	FUnrealCanvasAnnotationSpawnableLocatorFragment::FragmentType = LocatorModule.RegisterFragmentType<FUnrealCanvasAnnotationSpawnableLocatorFragment>(Parameters);
}

void FUnrealCanvasSpatialAnnotationsModule::ShutdownModule()
{
	if (UE::UniversalObjectLocator::IUniversalObjectLocatorModule* LocatorModule = FModuleManager::GetModulePtr<UE::UniversalObjectLocator::IUniversalObjectLocatorModule>("UniversalObjectLocator"))
	{
		LocatorModule->UnregisterFragmentType(FUnrealCanvasAnnotationSpawnableLocatorFragment::FragmentType);
	}
}

IMPLEMENT_MODULE(FUnrealCanvasSpatialAnnotationsModule, UnrealCanvasAnnotations)
