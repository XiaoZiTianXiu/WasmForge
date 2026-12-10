// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Implementations/ThumbnailBaseProcessor.h"

#include "SemanticSearchModule.h"
#include "CaptureVisuals/CaptureVisuals.h"
#include "CaptureVisuals/CaptureVisualsShared.h"
#include "Containers/Ticker.h"
#include "DerivedDataRequestOwner.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "ImageCore.h"
#include "Misc/Guid.h"
#include "Misc/ObjectThumbnail.inl"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "RenderingThread.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SemanticSearch
{

bool PrepareThumbnail(FObjectThumbnail& Thumbnail, FAssetMedia& OutMedia, FString& OutError)
{
	// Convert the format from BGRA8 to RGBA8 inplace
	Thumbnail.DecompressImageData();
	if (!ensure(Thumbnail.GetImage().Format == ERawImageFormat::BGRA8))
	{
		OutError = TEXT("Thumbnail was using an unexpected data format.");
		return false;
	}
	TArrayView<uint8> UncompressedImage = Thumbnail.AccessImageData();
	for (int32 PixelIndex = 0; PixelIndex < UncompressedImage.Num(); PixelIndex += 4)
	{
		constexpr int32 RedOffsetInBGRA8 = 2;
		Swap(UncompressedImage[PixelIndex], UncompressedImage[PixelIndex + RedOffsetInBGRA8]);
	}
	Thumbnail.CompressImageData();
	Thumbnail.AccessImageData().Empty();

	FThumbnailCompressionInterface* Compressor = Thumbnail.GetCompressor();
	if (!Compressor)
	{
		OutError = TEXT("Thumbnail compressor is null");
		return false;
	}

	OutMedia.MimeType = Compressor->GetMimeType();
	OutMedia.Data     = MoveTemp(Thumbnail.AccessCompressedImageData());
	return true;
}

bool LoadPackageThumbnail(const FAssetData& AssetData, FAssetMedia& OutMedia, FString& OutError)
{
	FString PackagePath;
	if (!FPackageName::DoesPackageExist(AssetData.PackageName.ToString(), &PackagePath))
		return false;
 
	FName ObjectFullName = *AssetData.GetFullName();
	TSet<FName> ObjectsFullName;
	ObjectsFullName.Add(ObjectFullName);
 
	FThumbnailMap ThumbnailMap;
	// Don't use the cache to avoid pollution. Consider revisiting this?
	if (!ThumbnailTools::LoadThumbnailsFromPackageDirectly(PackagePath, ObjectsFullName, ThumbnailMap, PackagePath))
		return false;
 
	FObjectThumbnail* Thumbnail = ThumbnailMap.Find(ObjectFullName);
	if (!Thumbnail)
		return false;
	return PrepareThumbnail(*Thumbnail, OutMedia, OutError);
}

void FThumbnailBaseAssetProcessor::GenerateCaptionRequest(const TSharedRef<const FAssetData>& InAsset, bool bUseSlowPath, DerivedData::FRequestOwner& RequestOwner, FOnRequestComplete OnRequestComplete) const
{
	if (IsEngineExitRequested())
	{
		OnRequestComplete(false, FCaptionRequest(), FString(), EAssetIndexFailureReason::None);
		return;
	}

	if (!bUseSlowPath)
	{
		FAssetMedia Media;
		FString Error;
		if (!LoadPackageThumbnail(*InAsset, Media, Error))
		{
			OnRequestComplete(false, FCaptionRequest(),
				Error.IsEmpty() ? FString(TEXT("Couldn't fetch an on-disk thumbnail for the asset")) : Error,
				EAssetIndexFailureReason::PreProcessor);
			return;
		}
		FCaptionRequest CaptionRequest;
		CaptionRequest.AssetMedia.Add(MoveTemp(Media));
		CaptionRequest.AssetPath = InAsset->GetObjectPathString();
		CaptionRequest.AssetType = InAsset->AssetClassPath.ToString();
		CaptionRequest.Metadata  = GetMetadata(InAsset);
		OnRequestComplete(true, MoveTemp(CaptionRequest), FString(), EAssetIndexFailureReason::None);
		return;
	}

	// Slow path: use FTSTicker because FCaptureVisuals::Orbit calls UWorld::Tick internally
	TSharedRef<FOnRequestComplete> SharedOnComplete =
		MakeShared<FOnRequestComplete>(MoveTemp(OnRequestComplete));

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[InAsset, &RequestOwner, this, SharedOnComplete](float /*DeltaTime*/) -> bool
	{
		DerivedData::FRequestBarrier Barrier(RequestOwner);

		const FString ObjectPath = InAsset->GetObjectPathString();
		const FString AssetClassPathStr = InAsset->AssetClassPath.ToString();
		UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath: entering for %s (class=%s)"), *ObjectPath, *AssetClassPathStr);

		// Pre-load gate: lets subclasses reject assets that would fatally crash inside LoadObject
		// (e.g., Blueprints whose parent class can't be resolved).
		FString PreLoadError;
		if (!CanLoadAsset(*InAsset, PreLoadError))
		{
			UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath: skipping %s — %s"),
				*ObjectPath, *PreLoadError);
			(*SharedOnComplete)(false, FCaptionRequest(),
				PreLoadError.IsEmpty() ? FString::Printf(TEXT("Slow path: asset rejected by pre-load check (%s)"), *ObjectPath) : MoveTemp(PreLoadError),
				EAssetIndexFailureReason::PreProcessor);
			return false;
		}

		UObject* Asset = LoadObject<UObject>(nullptr, *ObjectPath);
		if (!Asset)
		{
			(*SharedOnComplete)(false, FCaptionRequest(),
				FString::Printf(TEXT("Slow path: failed to load asset %s"), *ObjectPath),
				EAssetIndexFailureReason::PreProcessor);
			return false;
		}

		// Asset-class-specific preparation (e.g. UBP compile). No-op by default.
		PrepareAssetForSlowPathRender(Asset);

		// Make sure all queued render commands have run before we hand the asset to SceneCapture2D.
		FlushRenderingCommands();

		// Pin the asset across the async capture so a mid-render GC can't reap it.
		TStrongObjectPtr<UObject> StrongAsset(Asset);

		auto OnCapture = [InAsset, StrongAsset, this, SharedOnComplete, &RequestOwner]
			(TArray<FCaptureResult>&& Results, const FString& Error)
		{
			DerivedData::FRequestBarrier Barrier(RequestOwner);

			if (!Error.IsEmpty() || Results.IsEmpty())
			{
				FString FailMsg = Error.IsEmpty()
					? FString(TEXT("CaptureVisuals returned no images"))
					: Error;
				UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath: capture failed for %s: %s"),
					*InAsset->GetObjectPathString(), *FailMsg);
				(*SharedOnComplete)(false, FCaptionRequest(), MoveTemp(FailMsg),
					EAssetIndexFailureReason::PreProcessor);
				return;
			}

			FCaptionRequest Req;
			Req.AssetPath = InAsset->GetObjectPathString();
			Req.AssetType = InAsset->AssetClassPath.ToString();
			Req.Metadata  = GetMetadata(InAsset);
			for (FCaptureResult& R : Results)
			{
				Req.AssetMedia.Add(MoveTemp(R.Media));
			}
			UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath: capture OK for %s (%d image(s))"),
				*Req.AssetPath, Req.AssetMedia.Num());
			(*SharedOnComplete)(true, MoveTemp(Req), FString(),
				EAssetIndexFailureReason::None);
		};

		if (Cast<UStaticMesh>(Asset) || Cast<USkeletalMesh>(Asset))
		{
			FOrbitSettings Settings;
			Settings.NumShots = 2;
			FCaptureVisuals::Orbit({ Asset }, Settings, /*bDisableShadows=*/true, MoveTemp(OnCapture));
		}
		else
		{
			// const int32 Res = 512;
			// FCaptureVisuals::AssetThumbnail(Asset, Res, MoveTemp(OnCapture));
			(*SharedOnComplete)(false, FCaptionRequest(), 
				FString(TEXT("Unsupported asset type for slow path")), 
				EAssetIndexFailureReason::PreProcessor);
		}

		return false;
	}));
}

}
