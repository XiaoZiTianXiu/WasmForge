// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabBrowserApi.h"
#include "FabAssetInstaller.h"
#include "FabAuthentication.h"
#include "FabBrowser.h"
#include "FabModule.h"
#include "FabSettings.h"
#include "FabLog.h"
#include "FabWebLog.h"

#include "Async/Async.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Kismet/GameplayStatics.h"
#include "Internationalization/Culture.h"
#include "Misc/EngineVersion.h"
#include "Workflows/GenericDragDropWorkflow.h"
#include "Workflows/QuixelDragDropWorkflow.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FabBrowserApi)

void UFabBrowserApi::BeginDestroy()
{
	// Drag-drop workflows waiting on a signed url only finish through this delegate. An empty
	// asset id cancels every one of them; deferred so the cancel does not destroy actors during GC.
	// Skipped at exit, where the registry has already released every workflow.
	if (!IsEngineExitRequested() && OnSignedUrlGeneratedDelegate.IsBound())
	{
		AsyncTask(ENamedThreads::GameThread, [PendingCallbacks = MoveTemp(OnSignedUrlGeneratedDelegate)]()
		{
			PendingCallbacks.Broadcast(FString(), FFabAssetMetadata());
		});
	}

	Super::BeginDestroy();
}

void UFabBrowserApi::RegisterCallbacks(const FFabCallbacks& Callbacks)
{
	OnLogoutDelegate.Unbind();
	OnLoginDelegate.Unbind();
	OnLogEventDelegate.Unbind();

	if (Callbacks.OnLogout.IsValid())
	{
		OnLogoutDelegate.BindLambda(Callbacks.OnLogout);
	}

	if (Callbacks.OnLogin.IsValid())
	{
		OnLoginDelegate.BindLambda(Callbacks.OnLogin);
	}

	if (Callbacks.OnLogEvent.IsValid())
	{
		OnLogEventDelegate.BindLambda(Callbacks.OnLogEvent);
	}
}

void UFabBrowserApi::ExecuteOnLogoutCallback() const
{
	OnLogoutDelegate.ExecuteIfBound(0);
}

void UFabBrowserApi::ExecuteOnLoginCallback(const FString& AccessToken) const
{
	OnLoginDelegate.ExecuteIfBound(AccessToken);
}

void UFabBrowserApi::ExecuteOnLogEventCallback(const FString& JSONPayload) const
{
	OnLogEventDelegate.ExecuteIfBound(JSONPayload);
}

void UFabBrowserApi::AddToProject(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	IFabModule::Get().InstallAsset(DownloadUrl, AssetMetadata);
}

void UFabBrowserApi::InstallToProject(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	IFabModule::Get().InstallPlugin(DownloadUrl, AssetMetadata, /*bInstallToEngine*/ false);
}

void UFabBrowserApi::InstallToEngine(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	IFabModule::Get().InstallPlugin(DownloadUrl, AssetMetadata, /*bInstallToEngine*/ true);
}

void UFabBrowserApi::DragStart(const FFabAssetMetadata& AssetMetadata)
{
	FAB_LOG("Drag listing to project - %s", *AssetMetadata.AssetId);
	FAB_LOG("Listing type - %s", *AssetMetadata.AssetType);

	if (AssetMetadata.IsQuixel)
	{
		const TSharedRef<FQuixelDragDropWorkflow> QuixelDragDropWorkflow = MakeShared<FQuixelDragDropWorkflow>(
			AssetMetadata.AssetId,
			AssetMetadata.AssetName,
			AssetMetadata.ListingType
		);
		FabAssetInstaller::StartWorkflow(QuixelDragDropWorkflow);
	}
	else
	{
		const TSharedRef<FGenericDragDropWorkflow> DragDropWorkflow = MakeShared<FGenericDragDropWorkflow>(
			AssetMetadata.AssetId, AssetMetadata.AssetName);
		FabAssetInstaller::StartWorkflow(DragDropWorkflow);
	}
}

void UFabBrowserApi::OnDragInfoSuccess(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	// An empty asset id is reserved for BeginDestroy and would match every pending drag.
	if (AssetMetadata.AssetId.IsEmpty())
	{
		return;
	}

	// An empty url, as a refused one becomes, cancels the drag workflow waiting on it.
	OnSignedUrlGenerated().Broadcast(FabAssetInstaller::NormalizeDownloadUrl(DownloadUrl), AssetMetadata);
}

void UFabBrowserApi::OnDragInfoFailure(const FString& AssetId)
{
	FAB_LOG_ERROR("Drag drop failure for asset id %s", *AssetId);
	if (AssetId.IsEmpty())
	{
		return;
	}

	// Get the drag workflow
	FFabAssetMetadata Metadata;
	Metadata.AssetId = AssetId;
	OnSignedUrlGenerated().Broadcast("", Metadata);
}

FDelegateHandle UFabBrowserApi::AddSignedUrlCallback(TFunction<void(const FString&, const FFabAssetMetadata&)> Callback)
{
	return OnSignedUrlGenerated().AddLambda(Callback);
}

void UFabBrowserApi::Login()
{
	FabAuthentication::LoginUsingAccountPortal();
}

void UFabBrowserApi::Logout()
{
	FabAuthentication::DeletePersistentAuth();
	FFabBrowser::NotifyAllTabsLogout();
}

void UFabBrowserApi::OpenPluginSettings()
{
	FFabBrowser::ShowSettings();
}

FFabFrontendSettings UFabBrowserApi::GetSettings()
{
	const UFabSettings* FabSettings = GetDefault<UFabSettings>();

	FFabFrontendSettings FrontendSettings;
	if (FabSettings->PreferredDefaultFormat == EFabPreferredFormats::GLTF)
	{
		FrontendSettings.preferredformat = "gltf";
	}
	else if (FabSettings->PreferredDefaultFormat == EFabPreferredFormats::FBX)
	{
		FrontendSettings.preferredformat = "fbx";
	}
	if (FabSettings->PreferredQualityTier == EFabPreferredQualityTier::Low)
	{
		FrontendSettings.preferredquality = "low";
	}
	else if (FabSettings->PreferredQualityTier == EFabPreferredQualityTier::Medium)
	{
		FrontendSettings.preferredquality = "medium";
	}
	else if (FabSettings->PreferredQualityTier == EFabPreferredQualityTier::High)
	{
		FrontendSettings.preferredquality = "high";
	}
	else if (FabSettings->PreferredQualityTier == EFabPreferredQualityTier::Raw)
	{
		FrontendSettings.preferredquality = "raw";
	}

	return FrontendSettings;
}

void UFabBrowserApi::SetPreferredQualityTier(const FString& preferredquality)
{
	UFabSettings* FabSettings = GetMutableDefault<UFabSettings>();
	if (preferredquality == "low")
	{
		FabSettings->PreferredQualityTier = EFabPreferredQualityTier::Low;
	}
	else if (preferredquality == "medium")
	{
		FabSettings->PreferredQualityTier = EFabPreferredQualityTier::Medium;
	}
	else if (preferredquality == "high")
	{
		FabSettings->PreferredQualityTier = EFabPreferredQualityTier::High;
	}
	else if (preferredquality == "raw")
	{
		FabSettings->PreferredQualityTier = EFabPreferredQualityTier::Raw;
	}

	FabSettings->SaveConfig();
}

FFabApiVersion UFabBrowserApi::GetApiVersion()
{
	FFabApiVersion ApiVersion;
	const FEngineVersion EngineVersion = FEngineVersion::Current();
	const uint16 MajorVersion = EngineVersion.GetMajor();
	const uint16 MinorVersion = EngineVersion.GetMinor();

	ApiVersion.ue = FString::FromInt(MajorVersion) + "." + FString::FromInt(MinorVersion);
	ApiVersion.api = "1.1.0";

	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin("Fab"); Plugin.IsValid())
	{
		const FPluginDescriptor& PluginDescriptor = Plugin->GetDescriptor();

		const FString PluginVersion = PluginDescriptor.VersionName;
		ApiVersion.pluginversion = PluginVersion;
	}

	ApiVersion.platform = UGameplayStatics::GetPlatformName();

	// Supported features
	FFabSupportedFeatures SupportedFeatures;
	SupportedFeatures.banners = true;

	ApiVersion.supportedfeatures = SupportedFeatures;

	ApiVersion.selectedlocale = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	ApiVersion.selectedlocalename = FInternationalization::Get().GetCurrentLanguage()->GetName();

	return ApiVersion;
}

void UFabBrowserApi::OpenInNewTab(const FString& Url)
{
	FAB_LOG("OpenInNewTab %s", *Url);
	FFabBrowser::OpenInNewTab(Url);
}

void UFabBrowserApi::OpenUrlInBrowser(const FString& Url)
{
	FAB_LOG("OpenUrlInBrowser %s", *Url);
	FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
}

void UFabBrowserApi::CopyToClipboard(const FString& Content)
{
	FPlatformApplicationMisc::ClipboardCopy(*Content);
}

void UFabBrowserApi::PluginOpened()
{
	FFabBrowser::LogEvent(
		{
			"click",
			"button",
			"startPlugin",
			"openFabPlugin",
			"interaction",
			{
				"Fab_UE5_Plugin",
				GetApiVersion()
			}
		}
	);
}

FString UFabBrowserApi::GetUrl()
{
	return FFabBrowser::GetUrl();
}

void UFabBrowserApi::LogError(const FString& Payload)
{
	FabWebLog::Log(ELogVerbosity::Error, Payload);
}

void UFabBrowserApi::LogWarning(const FString& Payload)
{
	FabWebLog::Log(ELogVerbosity::Warning, Payload);
}

void UFabBrowserApi::LogDisplay(const FString& Payload)
{
	FabWebLog::Log(ELogVerbosity::Display, Payload);
}

void UFabBrowserApi::LogVerbose(const FString& Payload)
{
	FabWebLog::Log(ELogVerbosity::Verbose, Payload);
}

FString UFabBrowserApi::GetAuthToken()
{
	// Shared with the native API clients rather than kept as a second copy of the same rule. The
	// two drifting apart is exactly the failure this is prone to: the web app would honour
	// CustomAuthToken while a native request against the same local Fab did not.
	return FabAuthentication::GetApiAuthToken();
}

FString UFabBrowserApi::GetRefreshToken()
{
	return FabAuthentication::GetRefreshToken();
}
