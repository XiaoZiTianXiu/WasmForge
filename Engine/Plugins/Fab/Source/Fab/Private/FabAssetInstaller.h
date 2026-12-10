// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

struct FFabAssetMetadata;
class IFabWorkflow;

namespace FabAssetInstaller
{
	/**
	 * Whether a download location is a UNC path on the internal build share that Gamedev serves.
	 *
	 * Matched through the separator after the host, so that \\epicgames.net.example.com\ - a host
	 * anyone can register - is not taken for it. Only these paths become file:// urls.
	 */
	bool IsInternalShareUrl(const FString& Url);

	/** Whether a download, or any CDN root it fetches chunks from, is on the internal build share. */
	bool UsesInternalShare(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata);

	/**
	 * The url to hand the download layer for a manifest or file, or empty, with an error logged, when
	 * the editor must not fetch from DownloadUrl.
	 *
	 * Allows http, https and the internal build share, whose paths become file:// urls. The Fab web
	 * page hands over urls that nothing else has checked, so every web-page path runs them through
	 * this. Any other location - a UNC path to another host, or a file:// url - would make Windows
	 * connect over SMB and offer the user's credentials to that host.
	 */
	FString NormalizeDownloadUrl(const FString& DownloadUrl);

	/**
	 * Registers the workflow with FFabActiveWorkflowRegistry and executes it, or does nothing when a
	 * workflow for the same asset id is already in flight.
	 */
	void StartWorkflow(const TSharedRef<IFabWorkflow>& InWorkflow);

	/**
	 * Starts the import workflow for an already-resolved Fab asset.
	 *
	 * Chooses the workflow from FFabAssetMetadata::AssetType, so the caller is responsible for
	 * having resolved a download url of the matching shape: a BuildPatchServices manifest url for
	 * unreal-engine assets (with the CDN roots in DistributionPointBaseUrls), or a direct file url
	 * for the exchange formats.
	 *
	 * Fire and forget. Returns long before the asset is imported. Most workflows start before this
	 * returns, but an unreal-engine pack is queued for the next game-thread tick, so the call can
	 * return before that workflow starts. Either way it is tracked before this returns - unless
	 * AssetType is one no branch here or registered IFabWorkflowFactory handles, the factory
	 * declines to create a workflow, NormalizeDownloadUrl refuses DownloadUrl, or an unreal-engine
	 * manifest url holds a ',' or has no CDN root left; those calls log an error and track nothing.
	 * A CDN root of any other kind, or one holding a ',', is dropped with an error. A duplicate
	 * call for an asset already in flight is ignored.
	 *
	 * Nothing here touches the web view: this is reachable with no Fab tab open.
	 */
	void InstallAsset(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata);

	/**
	 * Starts the plugin install workflow for an already-resolved Fab code plugin.
	 *
	 * A separate entry point rather than another branch inside InstallAsset, because the choice is
	 * not visible in the metadata: a code_plugin resolves to a BuildPatchServices manifest whose
	 * AssetType is "unreal-engine", exactly like an asset pack. Only the listing's distribution
	 * method tells the two apart, so the caller has to make the choice.
	 *
	 * Fire and forget, a duplicate call for an asset already in flight is ignored, and download
	 * locations are held to the same rule - all as InstallAsset. The plugin is mounted once the
	 * download finishes and the user is then asked to restart; nothing here waits for either.
	 *
	 * Must be called on the game thread: the workflow creates its progress notification during
	 * Execute.
	 *
	 * @param bInstallToEngine true installs into the engine's Plugins/Marketplace directory, which
	 *        needs a writable engine. false installs into the project, which does not.
	 */
	void InstallPlugin(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata, bool bInstallToEngine);
}
