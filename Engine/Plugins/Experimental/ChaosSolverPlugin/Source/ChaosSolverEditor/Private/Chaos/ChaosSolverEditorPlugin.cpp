// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Chaos/ChaosSolverEditorPlugin.h"

#include "Chaos/ChaosSolverEditorStyle.h"
#include "PropertyEditorModule.h"
#include "ChaosSolverEditorDetails.h"

TOptional<FChaosSolverEditorStyle> FChaosSolverEditorStyle::Singleton;

IMPLEMENT_MODULE( IChaosSolverEditorPlugin, ChaosSolverEditor )

void IChaosSolverEditorPlugin::StartupModule()
{
	FChaosSolverEditorStyle::Get();

	if (GIsEditor && !IsRunningCommandlet())
	{
	}

	// Register details view customizations
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyModule.RegisterCustomPropertyTypeLayout("ChaosDebugSubstepControl", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FChaosDebugSubstepControlCustomization::MakeInstance));
}


void IChaosSolverEditorPlugin::ShutdownModule()
{
	// Unregister details view customizations
	FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyModule.UnregisterCustomPropertyTypeLayout("ChaosDebugSubstepControl");
}



