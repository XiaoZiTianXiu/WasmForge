// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"

class UMovieGraphConfig;
class UMoviePipelineBasicConfig;

namespace UE::MovieRenderPipelineEditor::Private
{
	/** Generates a graph from a Basic config, prompts for an asset location, saves it, and returns the saved graph asset. */
	bool SaveBasicConfigAsGraphConfig(UMoviePipelineBasicConfig* InBasicConfig, UMovieGraphConfig*& OutGraphConfig);

	/**
	 * Generates a graph from a Basic config and saves it to InAssetPath without showing any UI. InAssetPath may be a long package
	 * name (/Game/Folder/Name) or a top-level object path with a matching asset name (/Game/Folder/Name.Name).
	 * Fails if an asset already exists there unless bInOverwriteExisting is true. Even with overwriting enabled, only an existing
	 * UMovieGraphConfig can be replaced: fails if the object there is of another class, if the package exists on disk but does not
	 * contain the expected top-level asset, or if the package cannot be fully loaded.
	 * An existing graph is overwritten in place, so references to it stay valid. If the save then fails, the file on disk is unchanged,
	 * but the graph keeps the new data in memory and its package is left dirty.
	 */
	bool SaveBasicConfigAsGraphConfigToAsset(UMoviePipelineBasicConfig* InBasicConfig, const FString& InAssetPath, const bool bInOverwriteExisting, UMovieGraphConfig*& OutGraphConfig, FText& OutErrorReason);
}
