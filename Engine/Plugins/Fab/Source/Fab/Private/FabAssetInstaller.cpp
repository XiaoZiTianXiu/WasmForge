// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabAssetInstaller.h"

#include "FabActiveWorkflowRegistry.h"
#include "FabLog.h"
#include "FabWorkflowFactoryRegistry.h"

#include "Algo/AnyOf.h"
#include "Async/Async.h"

#include "Workflows/FabWorkflow.h"
#include "Workflows/GenericImportWorkflow.h"
#include "Workflows/MetaHumanImportWorkflow.h"
#include "Workflows/PackImportWorkflow.h"
#include "Workflows/PluginInstallWorkflow.h"
#include "Workflows/QuixelImportWorkflow.h"

namespace
{
	/** An http or https url, or a path on the internal build share. See NormalizeDownloadUrl for why. */
	bool IsFetchableLocation(const FString& Location)
	{
		return Location.StartsWith(TEXT("https://"))
			|| Location.StartsWith(TEXT("http://"))
			|| FabAssetInstaller::IsInternalShareUrl(Location);
	}

	/**
	 * Whether a location would break the "manifest,root,root" list that the pack and plugin downloads
	 * split on ','. The part after a ',' inside one would become a content source that no check here
	 * has seen - a UNC path to another host, for one.
	 */
	bool ContainsListDelimiter(const FString& Location)
	{
		return Location.Contains(TEXT(","));
	}

	/**
	 * The CDN roots joined as the pack and plugin workflows take them, without any root the editor
	 * must not fetch from.
	 *
	 * Kept unconverted: BuildPatchServices reads any root that is not http from the file system, so a
	 * root on the internal share works as a UNC path.
	 */
	FString JoinCdnRoots(const FFabAssetMetadata& AssetMetadata)
	{
		TArray<FString> Roots;
		for (const FString& Root : AssetMetadata.DistributionPointBaseUrls)
		{
			if (IsFetchableLocation(Root) && !ContainsListDelimiter(Root))
			{
				Roots.Add(Root);
			}
			else
			{
				FAB_LOGF_ERROR("Ignoring a CDN root for %ls that the editor does not fetch from.", *AssetMetadata.AssetId);
			}
		}

		return FString::Join(Roots, TEXT(","));
	}
}

bool FabAssetInstaller::IsInternalShareUrl(const FString& Url)
{
	return Url.StartsWith(TEXT("\\\\epicgames.net\\"));
}

bool FabAssetInstaller::UsesInternalShare(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	return IsInternalShareUrl(DownloadUrl) || Algo::AnyOf(AssetMetadata.DistributionPointBaseUrls, &IsInternalShareUrl);
}

void FabAssetInstaller::StartWorkflow(const TSharedRef<IFabWorkflow>& InWorkflow)
{
	if (FFabActiveWorkflowRegistry::TryAddWorkflow(InWorkflow))
	{
		InWorkflow->Execute();
	}
}

FString FabAssetInstaller::NormalizeDownloadUrl(const FString& DownloadUrl)
{
	if (!IsFetchableLocation(DownloadUrl))
	{
		FAB_LOG_ERROR("Refusing a download location that is not http, https or the internal build share.");
		return FString();
	}

	if (FabAssetInstaller::IsInternalShareUrl(DownloadUrl))
	{
		return TEXT("file://") + DownloadUrl.RightChop(2);
	}

	return DownloadUrl;
}

void FabAssetInstaller::InstallAsset(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata)
{
	FAB_LOGF("Add listing to project - %ls", *AssetMetadata.AssetId);
	FAB_LOGF("Listing type - %ls", *AssetMetadata.AssetType);

	const FString FinalDownloadUrl = NormalizeDownloadUrl(DownloadUrl);
	if (FinalDownloadUrl.IsEmpty())
	{
		return;
	}

	if (AssetMetadata.AssetType == "unreal-engine")
	{
		if (ContainsListDelimiter(FinalDownloadUrl))
		{
			FAB_LOGF_ERROR("Refusing a manifest url for %ls that contains a ','.", *AssetMetadata.AssetId);
			return;
		}

		// BuildPatchServices fetches every chunk from these roots, so without one the download could
		// only fail later, after the caller has been told it started.
		const FString BaseUrls = JoinCdnRoots(AssetMetadata);
		if (BaseUrls.IsEmpty())
		{
			FAB_LOGF_ERROR("Refusing the manifest for %ls: no CDN root is left to fetch its chunks from.", *AssetMetadata.AssetId);
			return;
		}

		FAB_LOGF("Base Url %ls", *BaseUrls);

		const TSharedRef<FPackImportWorkflow> PackImportWorkflow = MakeShared<FPackImportWorkflow>(
			AssetMetadata.AssetId, AssetMetadata.AssetName, FinalDownloadUrl, BaseUrls);
		if (!FFabActiveWorkflowRegistry::TryAddWorkflow(PackImportWorkflow))
		{
			return;
		}

		// Weak, because the registry owns the workflow. A task still queued when the module shuts down
		// then finds it gone and does nothing - a strong capture would run it after shutdown, and its
		// download would load BuildPatchServices again with nothing left to unload it.
		const TWeakPtr<FPackImportWorkflow> WeakPackImportWorkflow = PackImportWorkflow;
		AsyncTask(ENamedThreads::Type::GameThread, [WeakPackImportWorkflow]()
		{
			if (const TSharedPtr<FPackImportWorkflow> Workflow = WeakPackImportWorkflow.Pin())
			{
				Workflow->Execute();
			}
		});
		return;
	}

	if (AssetMetadata.IsQuixel)
	{
		const TSharedRef<FQuixelImportWorkflow> QuixelImportWorkflow = MakeShared<FQuixelImportWorkflow>(
			AssetMetadata.AssetId, AssetMetadata.AssetName, FinalDownloadUrl);
		StartWorkflow(QuixelImportWorkflow);
		return;
	}

	if (AssetMetadata.AssetType == "gltf" || AssetMetadata.AssetType == "glb" || AssetMetadata.AssetType == "fbx")
	{
		const TSharedRef<FGenericImportWorkflow> InterchangeImportWorkflow = MakeShared<FGenericImportWorkflow>(
			AssetMetadata.AssetId, AssetMetadata.AssetName, FinalDownloadUrl);
		StartWorkflow(InterchangeImportWorkflow);
		return;
	}

	if (AssetMetadata.AssetType == "metahuman")
	{
		const TSharedRef<FMetaHumanImportWorkflow> MetaHumanImportWorkflow = MakeShared<FMetaHumanImportWorkflow>(
			AssetMetadata.AssetId, AssetMetadata.AssetName, FinalDownloadUrl);
		StartWorkflow(MetaHumanImportWorkflow);
		return;
	}

	if (const TSharedPtr<IFabWorkflowFactory> ImportWorkflowFactory = FFabWorkflowFactoryRegistry::GetFactory(AssetMetadata.AssetType))
	{
		// Create is a registered extension point that other plugins implement, and it is allowed to
		// decline, unlike the MakeShared calls above.
		const TSharedPtr<IFabWorkflow> ImportWorkflow = ImportWorkflowFactory->Create(AssetMetadata, FinalDownloadUrl);
		if (!ImportWorkflow)
		{
			FAB_LOGF_ERROR("The workflow factory for asset type %ls produced no workflow.", *AssetMetadata.AssetType);
			return;
		}

		StartWorkflow(ImportWorkflow.ToSharedRef());
		return;
	}

	FAB_LOGF_ERROR("Asset type not handled %ls", *AssetMetadata.AssetType);
}

void FabAssetInstaller::InstallPlugin(const FString& DownloadUrl, const FFabAssetMetadata& AssetMetadata, bool bInstallToEngine)
{
	FAB_LOGF("Install plugin to %ls - %ls", bInstallToEngine ? TEXT("engine") : TEXT("project"), *AssetMetadata.AssetId);

	const FString FinalDownloadUrl = NormalizeDownloadUrl(DownloadUrl);
	if (FinalDownloadUrl.IsEmpty())
	{
		return;
	}

	if (ContainsListDelimiter(FinalDownloadUrl))
	{
		FAB_LOGF_ERROR("Refusing a manifest url for %ls that contains a ','.", *AssetMetadata.AssetId);
		return;
	}

	// As for a pack: without a root, BuildPatchServices has nowhere to fetch the plugin's chunks from.
	const FString BaseUrls = JoinCdnRoots(AssetMetadata);
	if (BaseUrls.IsEmpty())
	{
		FAB_LOGF_ERROR("Refusing the manifest for %ls: no CDN root is left to fetch its chunks from.", *AssetMetadata.AssetId);
		return;
	}

	const TSharedRef<FPluginInstallWorkflow> PluginInstallWorkflow = MakeShared<FPluginInstallWorkflow>(
		AssetMetadata.AssetId,
		AssetMetadata.AssetName,
		FinalDownloadUrl,
		BaseUrls,
		bInstallToEngine);

	// Executed inline rather than deferred to a later tick as the pack branch above is. Both callers
	// are already on the game thread, and this keeps the timing of the browser API's plugin install
	// - the path that has always started this workflow - exactly as it was.
	StartWorkflow(PluginInstallWorkflow);
}
