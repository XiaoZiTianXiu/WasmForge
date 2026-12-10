// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"

#include "Workflows/FabWorkflow.h"

#define MS_MODULE_NAME TEXT("Fab")

/** What IFabModule::EnsureSignedIn found. */
enum class EFabSignInResult : uint8
{
	/** An account is signed in, or a custom auth token stands in for one: GetAuthTokenForUrl gives a token. */
	SignedIn,

	/** No account is signed in, and none could be restored without the user. IFabModule::SignIn can fix this. */
	NotSignedIn,

	/** This editor has no EOS platform - an Emporium editor or a commandlet - so no sign-in can succeed this session. */
	Unavailable,

	/** The Fab address in Fab settings is not https and no custom auth token is set, so the Epic sign-in is not sent to it. */
	InsecureHost,
};

DECLARE_DELEGATE_OneParam(FFabSignInDelegate, EFabSignInResult /*Result*/);

/** Where IFabModule's download or install of a listing stands. */
enum class EFabListingOperationState : uint8
{
	Downloading,

	/** The download stopped at IFabModule::PauseListingOperation, until ResumeListingOperation. */
	Paused,

	/** Downloaded, and being imported into the project, mounted as a plugin or placed as a project. */
	Installing,

	Succeeded,

	/** FFabListingOperationStatus::Error says why. */
	Failed,

	/** Stopped by IFabModule::CancelListingOperation. */
	Cancelled,
};

/** What IFabModule::GetListingOperationStatus reports for one listing. */
struct FFabListingOperationStatus
{
	EFabListingOperationState State = EFabListingOperationState::Downloading;

	/** How much of the download is done, from 0 to 1. */
	float Progress = 0.0f;

	uint64 DownloadedBytes = 0;

	/** 0 until the download knows its size. */
	uint64 TotalBytes = 0;

	/** 0 when nothing is downloading. */
	double BytesPerSecond = 0.0;

	/** Why the operation failed, when State is Failed. Empty otherwise. */
	FString Error;
};

class IFabModule : public IModuleInterface
{
public:
	static inline IFabModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IFabModule>(MS_MODULE_NAME);
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(MS_MODULE_NAME);
	}

	/**
	 * The module if it is loaded, null otherwise.
	 *
	 * Never asks for a load, unlike Get(), so it is safe from a callback that can run after the
	 * module has shut down. FabToolset is shut down after this module, so its tools use this.
	 */
	static inline IFabModule* GetPtr()
	{
		return FModuleManager::GetModulePtr<IFabModule>(MS_MODULE_NAME);
	}

	/**
	 * Starts the import of an already-resolved Fab asset.
	 *
	 * DownloadUrl must match the shape implied by AssetMetadata.AssetType: a BuildPatchServices
	 * manifest url for unreal-engine assets, with the CDN roots in DistributionPointBaseUrls, or a
	 * direct file url for the exchange formats.
	 *
	 * Fire and forget - this returns long before the asset is imported. An unreal-engine pack is
	 * queued for the next game-thread tick, so the call can return before that workflow starts. A
	 * call for an asset already in flight is ignored. Otherwise the asset counts as in flight from
	 * the moment this returns, unless AssetType is one neither this module nor a registered
	 * IFabWorkflowFactory handles, the factory declines to create a workflow, or the download or a
	 * CDN root is on the internal build share and the Fab environment is not Gamedev, the one that
	 * serves it; those calls log an error and start nothing. Nothing is returned, so a caller that
	 * needs to know can check IsAssetOperationInProgress(AssetMetadata.AssetId) afterwards.
	 *
	 * Requires no Fab tab: the download and import are entirely native.
	 */
	virtual void InstallAsset(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata) = 0;

	/**
	 * Starts the install of an already-resolved Fab code plugin.
	 *
	 * Separate from InstallAsset because a code plugin and an asset pack resolve to the same thing -
	 * a BuildPatchServices manifest with AssetType "unreal-engine" - and only the listing's
	 * distribution method says which is which.
	 *
	 * Fire and forget, a second call for an asset already in flight is ignored, and the internal build
	 * share is refused outside Gamedev - all as InstallAsset. The plugin is mounted when the download
	 * finishes, and the user is then asked to restart the editor; this returns long before either.
	 *
	 * Must be called on the game thread.
	 *
	 * @param bInstallToEngine true installs into the engine, which needs a writable engine
	 *        directory and explicit enablement in the .uproject. false installs into the project,
	 *        where the plugin is discovered on the next restart.
	 */
	virtual void InstallPlugin(
		const FString& DownloadUrl,
		const FFabAssetMetadata& AssetMetadata,
		bool bInstallToEngine) = 0;

	/**
	 * Starts the install of an already-resolved Fab project: an unreal-engine listing whose
	 * distribution method is complete_project. The project goes into a new folder, outside the
	 * open project.
	 *
	 * Fire and forget, a second call for a listing already in flight is ignored, and the internal
	 * build share is refused outside Gamedev - all as InstallAsset.
	 *
	 * Must be called on the game thread.
	 *
	 * @param ParentDirectory absolute path of the folder to create the project's folder in.
	 * @param ProjectName name of the project's new folder and of its .uproject.
	 */
	virtual void InstallProject(
		const FString& DownloadUrl,
		const FFabAssetMetadata& AssetMetadata,
		const FString& ParentDirectory,
		const FString& ProjectName) = 0;

	/**
	 * Whether a download or import is already running for this asset.
	 *
	 * The table is module-wide on purpose. Callers that start their own workflows must consult this
	 * rather than keeping a private list, or the same asset can be fetched twice concurrently by
	 * two callers neither of which can see the other.
	 */
	virtual bool IsAssetOperationInProgress(const FString& AssetId) const = 0;

	/**
	 * Where the download or install of this listing stands: the running one, or else the last one
	 * this session.
	 *
	 * @return empty if no operation for ListingId ran this session.
	 */
	virtual TOptional<FFabListingOperationStatus> GetListingOperationStatus(const FString& ListingId) const = 0;

	/**
	 * Stops the download or install running for this listing. Files it already added to the
	 * project stay.
	 *
	 * @return false if nothing was running for it.
	 */
	virtual bool CancelListingOperation(const FString& ListingId) = 0;

	/**
	 * Pauses the download running for this listing.
	 *
	 * @return false if nothing is downloading for it, or its download cannot pause.
	 */
	virtual bool PauseListingOperation(const FString& ListingId) = 0;

	/**
	 * Resumes a paused download for this listing.
	 *
	 * @return false if nothing is paused for it.
	 */
	virtual bool ResumeListingOperation(const FString& ListingId) = 0;

	/**
	 * Removes what the last install of this listing added to the project.
	 *
	 * @param OutError why nothing was removed, when this returns false.
	 * @return false if nothing was removed.
	 */
	virtual bool UninstallListing(const FString& ListingId, FString& OutError) = 0;

	/**
	 * The base url of Fab's agents API for the environment in Fab settings, without a trailing slash -
	 * the live origin in Prod. Empty when no environment is configured.
	 *
	 * Read it for each request rather than keeping it: the user can switch the environment at any time.
	 */
	virtual FString GetAgentsApiHost() const = 0;

	/**
	 * The token to send, as a bearer, with a request to Url, or empty when there is none to send.
	 *
	 * Empty when nothing is signed in, and when Url is not a /p/agents/ route on GetAgentsApiHost(): a
	 * path with a "." or ".." segment or any character but letters, digits and "/-._~", or a query with
	 * a character RFC 3986 does not allow in one, is not one. The Epic sign-in's token goes to https urls
	 * only; a custom auth token set in Fab settings goes to the configured host whatever its scheme.
	 *
	 * Ask for it for each request rather than keeping it: it lives 120 minutes, so a kept one goes
	 * stale inside a single editor session.
	 */
	virtual FString GetAuthTokenForUrl(const FString& Url) const = 0;

	/**
	 * Makes sure a token is available for the agents API, restoring the Epic sign-in without the user
	 * when one was persisted, and reports what it found.
	 *
	 * Never opens a browser: only SignIn does, and only NotSignedIn is fixed by it. A custom auth token
	 * counts as signed in.
	 *
	 * Must be called on the game thread.
	 *
	 * OnComplete is invoked exactly once, on the game thread, and may be invoked before this returns. A
	 * call still waiting on the sign-in when the module shuts down is dropped without one.
	 */
	virtual void EnsureSignedIn(FFabSignInDelegate OnComplete) = 0;

	/**
	 * Starts interactive sign-in, opening the Epic account portal in the user's system browser.
	 *
	 * Returns as soon as the browser has been asked to open. Completion is the user's to perform
	 * and cannot be waited on, so a caller should re-try whatever it was doing rather than assume
	 * success. Only needed once per machine - after that the persisted credential is restored
	 * silently.
	 *
	 * @return false if sign-in could not be started at all.
	 */
	virtual bool SignIn() = 0;

	/**
	 * Signs the Epic account out and forgets the persisted credential. EnsureSignedIn reports the
	 * result. A custom auth token in Fab settings is not cleared.
	 */
	virtual void SignOut() = 0;
};
