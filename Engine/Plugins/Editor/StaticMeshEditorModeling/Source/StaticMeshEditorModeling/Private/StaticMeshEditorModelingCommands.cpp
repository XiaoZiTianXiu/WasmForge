// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StaticMeshEditorModelingCommands.h"
#include "Styling/AppStyle.h"
#include "Framework/Commands/UICommandInfo.h"

#define LOCTEXT_NAMESPACE "StaticMeshEditorModelingCommands"

FStaticMeshEditorModelingCommands::FStaticMeshEditorModelingCommands()
	: TCommands<FStaticMeshEditorModelingCommands>(TEXT("MeshModelingTools"), NSLOCTEXT("Contexts", "MeshModelingTools", "Static Mesh Editor - Modeling Tools"), NAME_None, FAppStyle::GetAppStyleSetName())
{}

void FStaticMeshEditorModelingCommands::RegisterCommands()
{
	UI_COMMAND(ToggleStaticMeshEditorModelingMode, "Enable Mesh Modeling Tools", "Toggles Mesh Modeling Tools on or off.", EUserInterfaceActionType::ToggleButton, FInputChord());
}

const FStaticMeshEditorModelingCommands& FStaticMeshEditorModelingCommands::Get()
{
	return TCommands<FStaticMeshEditorModelingCommands>::Get();
}

#undef LOCTEXT_NAMESPACE
