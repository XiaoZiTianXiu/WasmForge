// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabModule.h"

#include "Engine.h"

#include "FabActiveWorkflowRegistry.h"
#include "FabAgentsApi.h"
#include "FabAssetInstaller.h"
#include "FabAuthentication.h"
#include "FabBrowser.h"
#include "FabDownloader.h"
#include "FabLog.h"
#include "FabSettings.h"
#include "FabSettingsCustomization.h"
#include "InterchangeManager.h"

#include "PropertyEditorModule.h"
#include "Engine/RendererSettings.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleManager.h"

#include "Pipelines/Factories/InterchangeInstancedFoliageTypeFactory.h"

#include "Runtime/Launch/Resources/Version.h"

#if (ENGINE_MAJOR_VERSION >=5 && ENGINE_MINOR_VERSION <=3)

#include "Settings/EditorExperimentalSettings.h"

#endif

DEFINE_LOG_CATEGORY(LogFab)

class FFabModule : public IFabModule
{
public:
	virtual void StartupModule() override
	{
		// FabToolset links against ToolsetRegistry, which Fab lists as optional without enabling it.
		// Ahead of the Emporium early-out below: the toolset works there too.
		if (FModuleManager::Get().IsModuleLoaded(TEXT("ToolsetRegistry")))
		{
			FModuleManager::Get().LoadModule(TEXT("FabToolset"));
		}

		if (GIsEditor)
		{
			URendererSettings* RendererSettings                = GetMutableDefault<URendererSettings>();
			RendererSettings->bEnableVirtualTextureOpacityMask = true;
			RendererSettings->PostEditChange();

#if (ENGINE_MAJOR_VERSION >=5 && ENGINE_MINOR_VERSION <=3)
			{
				UEditorExperimentalSettings* EditorSettings    = GetMutableDefault<UEditorExperimentalSettings>();
				EditorSettings->bEnableAsyncTextureCompilation = false;
				EditorSettings->PostEditChange();
			}
#endif
		}
		
		if (GIsEditor && !IsRunningCommandlet())
		{
			// In UEFN, the Emporium plugin provides its own Fab UI and tab spawner. Skip registering
			// our entry points so Emporium's UI is the only one visible and all Fab invocations route
			// through Emporium's tab.
			const TSharedPtr<IPlugin> EmporiumPlugin = IPluginManager::Get().FindPlugin(TEXT("Emporium"));
			if (EmporiumPlugin.IsValid() && EmporiumPlugin->IsEnabled())
			{
				return;
			}

			FFabBrowser::Init();
			FabAuthentication::Init();

			FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
			PropertyModule.RegisterCustomClassLayout("FabSettings", FOnGetDetailCustomizationInstance::CreateStatic(&FFabSettingsCustomization::MakeInstance));

			auto RegisterItems = []()
			{
				UInterchangeManager::GetInterchangeManager().RegisterFactory(UInterchangeInstancedFoliageTypeFactory::StaticClass());
			};

			if (GEngine)
			{
				RegisterItems();
			}
			else
			{
				FCoreDelegates::GetOnPostEngineInit().AddLambda(RegisterItems);
			}

			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Fab"));

			if (Plugin.IsValid())
			{
				const FPluginDescriptor& Descriptor = Plugin->GetDescriptor();

				UE_LOGF(LogFab, Log,
					"Plugin initialized. VersionName: %ls (Version: %d) - Engine Version %ls",
					*Descriptor.VersionName,
					Descriptor.Version,
					*FEngineVersion::Current().ToString()
				);
			}
		}
	}

	virtual void ShutdownModule() override
	{
		// First, and unconditional. A workflow can hold the last reference to a BuildPatchServices
		// installer, which must be released before ShutdownBpsModule below. Workflows may also be in
		// flight in configurations that skipped the editor-only startup.
		FFabActiveWorkflowRegistry::Shutdown();

		// Unconditional for the same reason: IFabModule can start a BuildPatchServices download in
		// an Emporium editor too, and its ticker and module must go before Core's statics do. Does
		// nothing when no download ever loaded BuildPatchServices.
		FFabDownloadRequest::ShutdownBpsModule();

		// Unconditional as well: it drops sign-in waits that would otherwise keep a timeout on Core's
		// ticker past this module's end. Releases nothing where EOS was never set up.
		FabAuthentication::Shutdown();

		if (GIsEditor && !IsRunningCommandlet())
		{
			// Emporium (UEFN) skips the editor-only startup, so it has nothing registered to tear
			// down. This skips those registrations only: an Emporium editor can still have started
			// a native install through IFabModule, which is why the teardown above sits outside it.
			const TSharedPtr<IPlugin> EmporiumPlugin = IPluginManager::Get().FindPlugin(TEXT("Emporium"));
			const bool bEmporiumEnabled = EmporiumPlugin.IsValid() && EmporiumPlugin->IsEnabled();
			if (!bEmporiumEnabled)
			{
				if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
				{
					FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
					PropertyModule.UnregisterCustomClassLayout("FabSettings");
				}
				FFabBrowser::Shutdown();
			}
		}
	}

	virtual void InstallAsset(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata) override
	{
		if (IsRefusedInternalShare(DownloadUrl, AssetMetadata))
		{
			return;
		}

		FabAssetInstaller::InstallAsset(DownloadUrl, AssetMetadata);
	}

	virtual void InstallPlugin(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata, bool bInstallToEngine) override
	{
		if (IsRefusedInternalShare(DownloadUrl, AssetMetadata))
		{
			return;
		}

		FabAssetInstaller::InstallPlugin(DownloadUrl, AssetMetadata, bInstallToEngine);
	}

	virtual void InstallProject(
		const FString& DownloadUrl,
		const FFabAssetMetadata& AssetMetadata,
		const FString& ParentDirectory,
		const FString& ProjectName) override
	{
		// TODO: Refuse the internal share as InstallAsset does, then start an EFabDownloadType::BuildPatchProjectRequest into ParentDirectory/ProjectName.
		FAB_LOGF_ERROR("Not installing project %ls: project installs are not implemented yet.", *AssetMetadata.AssetId);
	}

	virtual bool IsAssetOperationInProgress(const FString& AssetId) const override
	{
		return FFabActiveWorkflowRegistry::IsInFlight(AssetId);
	}

	virtual TOptional<FFabListingOperationStatus> GetListingOperationStatus(const FString& ListingId) const override
	{
		// TODO: Read the running workflow from FFabActiveWorkflowRegistry, and keep each listing's last result for the session.
		return {};
	}

	virtual bool CancelListingOperation(const FString& ListingId) override
	{
		// TODO: Cancel the listing's workflow and its FFabDownloadRequest.
		return false;
	}

	virtual bool PauseListingOperation(const FString& ListingId) override
	{
		// TODO: Call FFabDownloadRequest::Pause on the listing's download.
		return false;
	}

	virtual bool ResumeListingOperation(const FString& ListingId) override
	{
		// TODO: Call FFabDownloadRequest::Resume on the listing's download.
		return false;
	}

	virtual bool UninstallListing(const FString& ListingId, FString& OutError) override
	{
		// TODO: Record the files each install adds, and remove them here unless one was changed, is loaded or is referenced.
		OutError = TEXT("Uninstalling a listing is not implemented yet.");
		return false;
	}

	virtual FString GetAgentsApiHost() const override
	{
		return FabAgentsApi::GetApiHost();
	}

	virtual FString GetAuthTokenForUrl(const FString& Url) const override
	{
		return FabAgentsApi::GetAuthTokenForUrl(Url);
	}

	virtual void EnsureSignedIn(FFabSignInDelegate OnComplete) override
	{
		FabAgentsApi::EnsureSignedIn(OnComplete);
	}

	virtual bool SignIn() override
	{
		return FabAuthentication::LoginUsingAccountPortal();
	}

	virtual void SignOut() override
	{
		// TODO: Call FabAuthentication::DeletePersistentAuth, as Fab.Logout does, and check that it also ends the live EOS session.
		FAB_LOGF_ERROR("Not signing out: sign-out is not implemented yet.");
	}

private:
	/**
	 * Whether a download for IFabModule's callers is on the internal build share outside Gamedev, the
	 * one environment that serves it. Logs why when it is.
	 *
	 * Checked here rather than where download-info is parsed, because only this module can see the
	 * environment. A UNC path makes Windows connect over SMB and offer the user's credentials to
	 * whichever host answers, which no other environment's response may cause. The Fab web page's own
	 * downloads do not come through here and keep FabAssetInstaller's rules.
	 */
	static bool IsRefusedInternalShare(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
	{
		if (GetDefault<UFabSettings>()->Environment == EFabEnvironment::Gamedev
			|| !FabAssetInstaller::UsesInternalShare(DownloadUrl, AssetMetadata))
		{
			return false;
		}

		FAB_LOGF_ERROR("Refusing the download for %ls: it is on the internal build share, which only the Gamedev environment serves.", *AssetMetadata.AssetId);
		return true;
	}
};

IMPLEMENT_MODULE(FFabModule, Fab);
