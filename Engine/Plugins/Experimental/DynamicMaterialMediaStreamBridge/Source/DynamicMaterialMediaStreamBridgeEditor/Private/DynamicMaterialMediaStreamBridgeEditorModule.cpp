// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicMaterialMediaStreamBridgeEditorModule.h"

#include "DMMaterialValueMediaStream.h"
#include "DMMaterialValueMediaStreamPropertyRowGenerator.h"
#include "DMMediaStreamStageSourceMenuExtender.h"
#include "IDynamicMaterialEditorModule.h"
#include "Modules/ModuleManager.h"

void FDynamicMaterialMediaStreamBridgeEditorModule::StartupModule()
{
	IDynamicMaterialEditorModule& DMEditorModule = IDynamicMaterialEditorModule::Get();
	DMEditorModule.RegisterComponentPropertyRowGeneratorDelegate<UDMMaterialValueMediaStream, FDMMaterialValueMediaStreamPropertyRowGenerator>();

	FDMMediaStreamStageSourceMenuExtender::Get().Integrate();
}

IMPLEMENT_MODULE(FDynamicMaterialMediaStreamBridgeEditorModule, DynamicMaterialMediaStreamBridgeEditor)
