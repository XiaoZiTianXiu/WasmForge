// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** One discovered <ProjectDir>/Config/<SharedFolderName>/<Folder>/project.json target. */
struct FUnrealCanvasProjectTargetInfo
{
	/** Subdirectory name — the value stored in settings. */
	FString FolderName;
	/** projectId from project.json (may be empty if absent). */
	FString ProjectId;
	/** projectName from project.json — display label for dropdowns. */
	FString ProjectName;
	/** Absolute path to project.json — the --project-config value. */
	FString ConfigPath;
};

/** Stateless helpers: every caller (module startup log, launch resolution,
 *  settings dropdowns) scans fresh, so there is no cache to go stale. The
 *  scan is a handful of small file reads. */
namespace UnrealCanvasProjectScanner
{
	/** Scan <ProjectDir>/Config/<SharedFolderName>/[*]/project.json. Malformed JSON files
	 *  are skipped with a log warning (the server would fail fast on them
	 *  anyway and the dropdown must not offer known-bad targets). */
	TArray<FUnrealCanvasProjectTargetInfo> ScanTargets();

	/** Find by folder name; nullptr if absent. */
	const FUnrealCanvasProjectTargetInfo* FindTarget(const TArray<FUnrealCanvasProjectTargetInfo>& Targets, const FString& FolderName);

	/** Resolve the effective target per the settings cascade:
	 *  per-user override (UUnrealCanvasBridgeSettings.ProjectTargetOverride) →
	 *  project default (UUnrealCanvasProjectSettings.ProjectTarget) → none.
	 *  Returns the absolute project.json path, or empty for developer mode.
	 *  A configured-but-missing target logs a warning, raises an editor
	 *  notification, and falls through to the next step. */
	FString ResolveProjectConfigPath(const TArray<FUnrealCanvasProjectTargetInfo>& Targets);
}
