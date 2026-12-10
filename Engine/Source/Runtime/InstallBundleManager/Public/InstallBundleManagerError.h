// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Experimental/UnifiedError/UnifiedError.h"
#include "Containers/Array.h"
#include "InstallBundleTypes.h"
#define UE_API INSTALLBUNDLEMANAGER_API

UE_DECLARE_ERROR_MODULE(UE_API, UE::InstallBundleManager);

namespace UE::InstallBundleManager
{
	INSTALLBUNDLEMANAGER_API const TArray<UE::UnifiedError::FError>& GetInnerErrors(const UE::UnifiedError::FError& InstallBundleManagerError);
}

// Init errors (from EInstallBundleManagerInitResult)
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::BuildMetaDataNotFound,				InitBuildMetaDataNotFound,				"Build metadata not found {ErrorMessage}: {InnerErrors}", (FString, ErrorMessage), (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::RemoteBuildMetaDataNotFound,		InitRemoteBuildMetaDataNotFound,		"Remote build metadata not found: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::BuildMetaDataDownloadError,		InitBuildMetaDataDownloadError,			"Failed to download build metadata: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::BuildMetaDataParsingError,			InitBuildMetaDataParsingError,			"Failed to parse build metadata: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::DistributionRootParseError,		InitDistributionRootParseError,			"Failed to parse distribution root: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::DistributionRootDownloadError,		InitDistributionRootDownloadError,		"Failed to download distribution root: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::ManifestArchiveError,				InitManifestArchiveError,				"Manifest archive error during initialization: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::ManifestCreationError,				InitManifestCreationError,				"Failed to create manifest: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::ManifestDownloadError,				InitManifestDownloadError,				"Failed to download manifest: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::BackgroundDownloadsIniDownloadError,InitBackgroundDownloadsIniDownloadError,"Failed to download background downloads configuration: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::NoInternetConnectionError,			InitNoInternetConnectionError,			"No internet connection during initialization: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::ConfigurationError,				InitConfigurationError,					"Configuration error during initialization \"{ErrorMessage}\": {InnerErrors}", (FString, ErrorMessage), (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::ClientPatchRequiredError,			InitClientPatchRequiredError,			"Client patch required during initialization: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::FailedToCreateBundleSourceError,	InitFailedToCreateBundleSourceError,	"Failed to create bundle source {SourceType}: {InnerErrors}", (FString, SourceType, "UNKNOWN"), (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::FailedToInitBundleSourceError,		InitFailedToInitBundleSourceError,		"Failed to initialize bundle source {SourceType}: {InnerErrors}", (FString, SourceType, "UNKNOWN"), (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::InitFallbackBundleSourceError,		InitFallbackBundleSourceError,			"Unable to find fallback bundle source: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::RecoverableError,					InitRecoverableError,					"Recoverable error during Bundle Source Init: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	EInstallBundleManagerInitResult::UnknownUnrecoverableError,			InitUnknownUnrecoverableError,			"Unrecoverable error hit but no informative error set.");

/*
// Bundle errors (from EInstallBundleResult)
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+1,	FailedPrereqRequiresLatestClient,	"Prerequisites require latest client: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+2,	FailedPrereqRequiresLatestContent,	"Prerequisites require latest content: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+3,	FailedCacheReserve,					"Failed to reserve cache space: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+4,	InstallError,						"Install error: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+5,	InstallerOutOfDiskSpaceError,		"Installer out of disk space: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+6,	ManifestArchiveError,				"Manifest archive error: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+7,	ConnectivityError,					"Connectivity error during bundle operation: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+8,	UserCancelledError,					"Bundle operation cancelled by user: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+9,	InitializationError,				"Bundle initialization error: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+10,	InitializationPending,				"Bundle initialization pending: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager,	100+11,	MetadataError,						"Bundle metadata error: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));

// Release errors (from EInstallBundleReleaseResult)
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager, 200+1, ReleaseManifestArchiveError,	"Manifest archive error during release: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager, 200+2, ReleaseUserCancelledError,	"Release cancelled by user: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));
UE_DECLARE_ERROR(UE_API, UE::InstallBundleManager, 200+3, ReleaseMetadataError,			"Metadata error during release: {InnerErrors}", (TArray<UE::UnifiedError::FError>, InnerErrors));

// Bundle context
UE_DECLARE_ERROR_CONTEXT(UE_API, UE::InstallBundleManager, BundleContext, "({BundleName})", (FName, BundleName, {}));
*/
#undef UE_API
