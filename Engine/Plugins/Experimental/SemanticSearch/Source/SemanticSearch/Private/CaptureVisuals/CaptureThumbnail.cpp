// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisualsShared.h"

#include "Containers/Ticker.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ObjectThumbnail.h"
#include "ObjectTools.h"
#include "RenderingThread.h"
#include "UObject/SoftObjectPath.h"

namespace
{

// Async load + compilation polling + warmup render + thumbnail capture.
struct FAssetThumbnailCapture : public TSharedFromThis<FAssetThumbnailCapture>
{
	static constexpr double TIMEOUT_SECS = 10.0;

	explicit FAssetThumbnailCapture(const FString& InAssetPath, int32 InSize,
		FCaptureVisualsCallback InOnComplete) :
		AssetPath(InAssetPath),
		Size(InSize),
		OnComplete(MoveTemp(InOnComplete)),
		StartTime(FPlatformTime::Seconds())
	{}

	static void Start(const FString& InAssetPath, int32 InSize,
		FCaptureVisualsCallback InOnComplete)
	{
		MakeShared<FAssetThumbnailCapture>(InAssetPath, InSize, MoveTemp(InOnComplete))
			->StartCapture();
	}

private:
	void StartCapture()
	{
		StreamableHandle = UAssetManager::Get().GetStreamableManager().RequestAsyncLoad(
			FSoftObjectPath(AssetPath), FStreamableDelegate());
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda(
				[This = AsShared().ToSharedPtr()](float) mutable -> bool
				{
					bool bContinue = This->OnTick();
					if (!bContinue) This.Reset();
					return bContinue;
				}));
	}

	bool OnTick()
	{
		if (FPlatformTime::Seconds() - StartTime > TIMEOUT_SECS)
		{
			OnComplete({}, FString::Printf(TEXT("Timed out loading asset: %s"), *AssetPath));
			return false;
		}

		TObjectPtr<UObject> Asset = FSoftObjectPath(AssetPath).ResolveObject();
		if (!Asset) return true;

		const IInterface_AsyncCompilation* AsyncComp =
			Cast<IInterface_AsyncCompilation>(Asset);
		if (AsyncComp && AsyncComp->IsCompiling()) return true;

		// UMaterialInstance::IsCompiling() only checks its own permutations;
		// check the base material separately.
		if (UMaterialInterface* MatInterface = Cast<UMaterialInterface>(Asset))
		{
			if (MatInterface->IsCompiling()) return true;
			if (UMaterial* Base = MatInterface->GetMaterial(); Base && Base->IsCompiling())
				return true;
		}

		if (UTexture* Texture = Cast<UTexture>(Asset))
		{
			if (!Texture->IsAsyncCacheComplete() || Texture->HasPendingInitOrStreaming())
				return true;
		}

		// Warmup render: force-initializes the preview scene; without it fast-loading assets render black.
		if (!bWarmupComplete)
		{
			FObjectThumbnail Warmup;
			ThumbnailTools::RenderThumbnail(
				Asset, Size, Size,
				ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush,
				nullptr, &Warmup);
			bWarmupComplete = true;
			return true;
		}

		StreamableHandle.Reset();
		TickerHandle.Reset();
		FlushRenderingCommands();

		FObjectThumbnail NewThumbnail;
		ThumbnailTools::RenderThumbnail(
			Asset, Size, Size,
			ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush,
			nullptr, &NewThumbnail);

		const int32 Width  = NewThumbnail.GetImageWidth();
		const int32 Height = NewThumbnail.GetImageHeight();
		const TArray<uint8>& ImageBytes = NewThumbnail.GetUncompressedImageData();
		const int32 ExpectedBytes = Width * Height * 4;

		if (Width == 0 || Height == 0 || ImageBytes.Num() != ExpectedBytes)
		{
			OnComplete({}, FString::Printf(
				TEXT("Failed to render thumbnail for: %s"), *Asset->GetPathName()));
			return false;
		}

		TArray<FColor> Colors;
		Colors.SetNumUninitialized(Width * Height);
		FMemory::Memcpy(Colors.GetData(), ImageBytes.GetData(), ImageBytes.Num());
		for (FColor& Color : Colors) Color.A = 255;  // no R/B swap — BitmapToPNG takes BGRA

		TArray<uint8> PNGBytes;
		if (BitmapToPNG(Colors, FIntPoint(Width, Height), PNGBytes))
		{
			FCaptureResult R;
			R.Media.Data     = MoveTemp(PNGBytes);
			R.Media.MimeType = TEXT("image/png");
			TArray<FCaptureResult> Results;
			Results.Add(MoveTemp(R));
			OnComplete(MoveTemp(Results), {});
		}
		else
		{
			OnComplete({}, FString::Printf(
				TEXT("Failed to encode thumbnail for: %s"), *Asset->GetPathName()));
		}
		return false;
	}

	FString AssetPath;
	int32   Size;
	FCaptureVisualsCallback OnComplete;
	TSharedPtr<FStreamableHandle> StreamableHandle;
	FTSTicker::FDelegateHandle TickerHandle;
	double StartTime;
	bool bWarmupComplete = false;
};

} // namespace

// ---------------------------------------------------------------------------
// FCaptureVisuals::AssetThumbnail — thumbnail capture for content browser assets
// ---------------------------------------------------------------------------

void FCaptureVisuals::AssetThumbnail(
	UObject*         InAsset,
	int32            Resolution,
	FCaptureVisualsCallback OnComplete)
{
	if (!InAsset)
	{
		OnComplete({}, TEXT("Asset is null."));
		return;
	}
	if (Cast<AActor>(InAsset))
	{
		OnComplete({}, TEXT("Cannot use CaptureAsset for scene actors. Use CaptureActors instead."));
		return;
	}
	FAssetThumbnailCapture::Start(InAsset->GetPathName(),
		FMath::Clamp(Resolution, 32, 1024),
		MoveTemp(OnComplete));
}

