// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InstallBundleManagerError.h"

UE_DEFINE_ERROR_MODULE(UE::InstallBundleManager);

namespace UE::InstallBundleManager
{
	static const TArray<UE::UnifiedError::FError> EmptyErrorArray;

	template<typename PayloadType>
	const TArray<UE::UnifiedError::FError>& GetInnerErrorsFromPayload(const UE::UnifiedError::FError& ErrorInfo)
	{
		const PayloadType* Context = ErrorInfo.GetErrorContext<PayloadType>();
		if (Context != nullptr)
		{
			return Context->InnerErrors;
		}
		return EmptyErrorArray;
	}

	const TArray<UE::UnifiedError::FError>& GetInnerErrors(const UE::UnifiedError::FError& InstallBundleManagerError)
	{
		if (InstallBundleManagerError.GetModuleId() != UE::InstallBundleManager::GetStaticModuleId())
		{
			return EmptyErrorArray;
		}

		switch (InstallBundleManagerError.GetErrorCode())
		{
		// Init errors (ErrorCode = EInstallBundleManagerInitResult value)
		case (int32)EInstallBundleManagerInitResult::BuildMetaDataNotFound:
			return GetInnerErrorsFromPayload<FInitBuildMetaDataNotFound>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::RemoteBuildMetaDataNotFound:
			return GetInnerErrorsFromPayload<FInitRemoteBuildMetaDataNotFound>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::BuildMetaDataDownloadError:
			return GetInnerErrorsFromPayload<FInitBuildMetaDataDownloadError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::BuildMetaDataParsingError:
			return GetInnerErrorsFromPayload<FInitBuildMetaDataParsingError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::DistributionRootParseError:
			return GetInnerErrorsFromPayload<FInitDistributionRootParseError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::DistributionRootDownloadError:
			return GetInnerErrorsFromPayload<FInitDistributionRootDownloadError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::ManifestArchiveError:
			return GetInnerErrorsFromPayload<FInitManifestArchiveError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::ManifestCreationError:
			return GetInnerErrorsFromPayload<FInitManifestCreationError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::ManifestDownloadError:
			return GetInnerErrorsFromPayload<FInitManifestDownloadError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::BackgroundDownloadsIniDownloadError:
			return GetInnerErrorsFromPayload<FInitBackgroundDownloadsIniDownloadError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::NoInternetConnectionError:
			return GetInnerErrorsFromPayload<FInitNoInternetConnectionError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::ConfigurationError:
			return GetInnerErrorsFromPayload<FInitConfigurationError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::ClientPatchRequiredError:
			return GetInnerErrorsFromPayload<FInitClientPatchRequiredError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::FailedToCreateBundleSourceError:
			return GetInnerErrorsFromPayload<FInitFailedToCreateBundleSourceError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::FailedToInitBundleSourceError:
			return GetInnerErrorsFromPayload<FInitFailedToInitBundleSourceError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::InitFallbackBundleSourceError:
			return GetInnerErrorsFromPayload<FInitFallbackBundleSourceError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::RecoverableError:
			return GetInnerErrorsFromPayload<FInitRecoverableError>(InstallBundleManagerError);
		case (int32)EInstallBundleManagerInitResult::UnknownUnrecoverableError:
			return EmptyErrorArray;

			/*
		// Bundle errors (ErrorCode = 100 + EInstallBundleResult value)
		case 100 + (int32)EInstallBundleResult::FailedPrereqRequiresLatestClient:
			return GetInnerErrorsFromPayload<FFailedPrereqRequiresLatestClient>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::FailedPrereqRequiresLatestContent:
			return GetInnerErrorsFromPayload<FFailedPrereqRequiresLatestContent>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::FailedCacheReserve:
			return GetInnerErrorsFromPayload<FFailedCacheReserve>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::InstallError:
			return GetInnerErrorsFromPayload<FInstallError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::InstallerOutOfDiskSpaceError:
			return GetInnerErrorsFromPayload<FInstallerOutOfDiskSpaceError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::ManifestArchiveError:
			return GetInnerErrorsFromPayload<FManifestArchiveError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::ConnectivityError:
			return GetInnerErrorsFromPayload<FConnectivityError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::UserCancelledError:
			return GetInnerErrorsFromPayload<FUserCancelledError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::InitializationError:
			return GetInnerErrorsFromPayload<FInitializationError>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::InitializationPending:
			return GetInnerErrorsFromPayload<FInitializationPending>(InstallBundleManagerError);
		case 100 + (int32)EInstallBundleResult::MetadataError:
			return GetInnerErrorsFromPayload<FMetadataError>(InstallBundleManagerError);

		// Release errors (ErrorCode = 200 + EInstallBundleReleaseResult value)
		case 200 + (int32)EInstallBundleReleaseResult::ManifestArchiveError:
			return GetInnerErrorsFromPayload<FReleaseManifestArchiveError>(InstallBundleManagerError);
		case 200 + (int32)EInstallBundleReleaseResult::UserCancelledError:
			return GetInnerErrorsFromPayload<FReleaseUserCancelledError>(InstallBundleManagerError);
		case 200 + (int32)EInstallBundleReleaseResult::MetadataError:
			return GetInnerErrorsFromPayload<FReleaseMetadataError>(InstallBundleManagerError);
				*/
		default:
			break;
		}
		return EmptyErrorArray;
	}
}

// Init errors
UE_DEFINE_ERROR(UE::InstallBundleManager, InitBuildMetaDataNotFound);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitRemoteBuildMetaDataNotFound);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitBuildMetaDataDownloadError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitBuildMetaDataParsingError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitDistributionRootParseError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitDistributionRootDownloadError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitManifestArchiveError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitManifestCreationError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitManifestDownloadError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitBackgroundDownloadsIniDownloadError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitNoInternetConnectionError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitConfigurationError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitClientPatchRequiredError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitFailedToCreateBundleSourceError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitFailedToInitBundleSourceError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitFallbackBundleSourceError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitRecoverableError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitUnknownUnrecoverableError);

/*
// Bundle errors
UE_DEFINE_ERROR(UE::InstallBundleManager, FailedPrereqRequiresLatestClient);
UE_DEFINE_ERROR(UE::InstallBundleManager, FailedPrereqRequiresLatestContent);
UE_DEFINE_ERROR(UE::InstallBundleManager, FailedCacheReserve);
UE_DEFINE_ERROR(UE::InstallBundleManager, InstallError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InstallerOutOfDiskSpaceError);
UE_DEFINE_ERROR(UE::InstallBundleManager, ManifestArchiveError);
UE_DEFINE_ERROR(UE::InstallBundleManager, ConnectivityError);
UE_DEFINE_ERROR(UE::InstallBundleManager, UserCancelledError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitializationError);
UE_DEFINE_ERROR(UE::InstallBundleManager, InitializationPending);
UE_DEFINE_ERROR(UE::InstallBundleManager, MetadataError);

// Release errors
UE_DEFINE_ERROR(UE::InstallBundleManager, ReleaseManifestArchiveError);
UE_DEFINE_ERROR(UE::InstallBundleManager, ReleaseUserCancelledError);
UE_DEFINE_ERROR(UE::InstallBundleManager, ReleaseMetadataError);
*/
UE_DEFINE_ERROR_CONTEXT(UE::InstallBundleManager, BundleContext);
