// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"

/**
 * Script action enum - represents each type of operation a script can perform
 */
enum class EIoStoreScriptAction
{
	LoadCloudBuild,      // Download and load a cloud build
	LoadCloudBuildIni,   // Load from a download.ini file (previously downloaded build)
	LoadDirectory,       // Load from a local directory
	ListBuilds,          // Query cloud builds and write JSON
	Wait,                // Wait/sleep for N seconds
	ExportAssets,        // Write assets JSON
	ExportDeps,          // Write dependencies JSON
	SelectAsset,         // Set asset search filter
	Quit,                // Close the app (exit 0)
};

/**
 * Single step in a script - action plus parameters
 */
struct FIoStoreScriptStep
{
	EIoStoreScriptAction Action;
	TMap<FString, FString> Params;  // Per-action key-value parameters (all params are strings, parsed as needed)

	FIoStoreScriptStep() : Action(EIoStoreScriptAction::Quit) {}
	FIoStoreScriptStep(EIoStoreScriptAction InAction) : Action(InAction) {}
};

/**
 * IoStore script - a sequence of steps to execute
 */
struct FIoStoreScript
{
	TArray<FIoStoreScriptStep> Steps;

	/**
	 * Load script from JSON file
	 * @param FilePath - Path to script JSON file
	 * @param OutScript - Loaded script (only valid if function returns true)
	 * @param OutError - Error message if loading fails
	 * @return true if script loaded successfully
	 */
	static bool LoadFromFile(const FString& FilePath, FIoStoreScript& OutScript, FString& OutError);
};
