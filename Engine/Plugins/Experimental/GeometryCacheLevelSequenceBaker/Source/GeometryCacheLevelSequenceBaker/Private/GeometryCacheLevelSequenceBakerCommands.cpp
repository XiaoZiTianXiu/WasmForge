// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheLevelSequenceBakerCommands.h"
#include "GeometryCacheLevelSequenceBakerStyle.h"

#define LOCTEXT_NAMESPACE "FGeometryCacheLevelSequenceBakerCommands"

FGeometryCacheLevelSequenceBakerCommands::FGeometryCacheLevelSequenceBakerCommands()
	: TCommands<FGeometryCacheLevelSequenceBakerCommands>(
		"GeometryCacheLevelSequenceBakerCommands", // Context name for fast lookup
		NSLOCTEXT("Contexts", "GeometryCacheLevelSequenceBakerCommands", "Geometry Cache Level Sequence Baker"), // Localized context name for displaying
		NAME_None, // Parent
		FGeometryCacheLevelSequenceBakerStyle::Get().GetStyleSetName() // Icon Style Set
		)
{
}

void FGeometryCacheLevelSequenceBakerCommands::RegisterCommands()
{
	UI_COMMAND(BakeGeometryCache, "Bake Geometry Cache", "Bake the selected skeletal meshes (all if none selected) to a Geometry Cache. (Shots and sub-scenes not supported)", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE

