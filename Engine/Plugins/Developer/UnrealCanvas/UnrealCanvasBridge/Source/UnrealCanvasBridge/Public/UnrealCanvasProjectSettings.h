// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UnrealCanvasProjectSettings.generated.h"

/**
 * Project-wide Unreal Canvas settings, persisted to Config/DefaultEditor.ini and
 * checked into source control. Declares which Unreal Canvas project target
 * (<ProjectDir>/Config/<SharedFolderName>/<Target>/project.json) this UE project uses;
 * The server receives it as --project-config at launch.
 * Per-user override lives on UUnrealCanvasBridgeSettings (Editor Preferences).
 * Accessible via Edit > Project Settings > Plugins > Unreal Canvas Bridge.
 */
UCLASS(Config=Editor, defaultconfig, meta=(DisplayName="Unreal Canvas Bridge"))
class UNREALCANVASBRIDGE_API UUnrealCanvasProjectSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditUndo() override;
#endif

	/**
	 * Folder name under <ProjectDir>/Config/<SharedFolderName>/ whose project.json is
	 * passed to the server as --project-config. Empty = no project default:
	 * the server launches in developer mode (all schemas, no approval gate)
	 * unless the per-user override on UUnrealCanvasBridgeSettings selects a target.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Project", meta=(DisplayName="Unreal Canvas Project Target"))
	FString ProjectTarget;

	/**
	 * An extension catalog the server lists from and trusts: an https URL, or a folder, holding
	 * the catalog's index.json. Unlike a catalog a user adds, extensions it marks to install by
	 * default install when the server starts, without asking (only those that run no code).
	 * Passed to the server as --plugins-catalog. Engine config can set it for every project; a
	 * project's own setting replaces it. Quote a URL written in an ini by hand: an unquoted //
	 * starts a comment there. Empty = only the catalogs the server and the user name.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Extensions", meta=(DisplayName="Extension Catalog"))
	FString ExtensionCatalog;
};
