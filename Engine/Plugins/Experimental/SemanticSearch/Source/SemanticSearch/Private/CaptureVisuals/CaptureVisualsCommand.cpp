// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisuals/CaptureVisualsCommand.h"

#include "CaptureVisuals/CaptureVisuals.h"
#include "CaptureVisuals/SequenceToVideo.h"
#include "Implementations/ThumbnailBaseProcessor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "ContentBrowserModule.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/ConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/ThreadSafeCounter.h"
#include "IContentBrowserSingleton.h"
#include "ISemanticSearchModule.h"
#include "Interfaces/IEmbeddingProvider.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{

struct FRunCaptureAssetState
{
	FString SaveDir;
	FString AssetName;
	FString AssetPath;
	FString AssetType;
	TArray<FString> ImageFilenames;
};

void SaveCaptureResults(
	const TArray<FCaptureResult>& Results,
	const FString& SaveDir,
	TArray<FString>& OutFilenames)
{
	for (int32 i = 0; i < Results.Num(); ++i)
	{
		const FString FileName = FString::Printf(TEXT("image_%d.png"), i);
		const FString FilePath = FPaths::Combine(SaveDir, FileName);
		if (FFileHelper::SaveArrayToFile(Results[i].Media.Data, *FilePath))
		{
			UE_LOG(LogSemanticSearchCapture, Display,
				TEXT("CaptureVisuals: saved %s"), *FilePath);
			OutFilenames.Add(FileName);
		}
		else
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("CaptureVisuals: failed to save %s"), *FilePath);
		}
	}
}

} // namespace


// ---------------------------------------------------------------------------
// RunCaptureOnly
// ---------------------------------------------------------------------------

void RunCaptureOnly(
	const TArray<FString>&         ObjectPaths,
	const FString&                 BaseDir,
	TSharedRef<FThreadSafeCounter> OutPendingAssets,
	int32                          OrbitNumShots,
	bool                           bOnlyThumbnail)
{
	for (int32 AssetIdx = 0; AssetIdx < ObjectPaths.Num(); ++AssetIdx)
	{
		UObject* Asset = LoadObject<UObject>(nullptr, *ObjectPaths[AssetIdx]);
		if (!Asset)
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("CaptureVisuals: could not load '%s' — skipping."), *ObjectPaths[AssetIdx]);
			continue;
		}

		const FString AssetName = FAssetData(Asset).AssetName.ToString();
		const FString AssetDir  = FPaths::Combine(BaseDir,
			FString::Printf(TEXT("Asset_%d_%s"), AssetIdx, *AssetName));
		IFileManager::Get().MakeDirectory(*AssetDir, /*Tree=*/true);

		auto OnCapture = [OutPendingAssets, AssetDir, AssetName](
			TArray<FCaptureResult>&& Results,
			const FString& Error) mutable
		{
			if (!Error.IsEmpty())
			{
				UE_LOG(LogSemanticSearchCapture, Warning,
					TEXT("CaptureVisuals: %s capture failed: %s"), *AssetName, *Error);
			}
			else
			{
				TArray<FString> Ignored;
				SaveCaptureResults(Results, AssetDir, Ignored);
			}
			OutPendingAssets->Decrement();
		};

		UAnimationAsset* Anim = !bOnlyThumbnail ? Cast<UAnimationAsset>(Asset) : nullptr;

		if (!bOnlyThumbnail && (Cast<UStaticMesh>(Asset) || Cast<USkeletalMesh>(Asset)))
		{
			FOrbitSettings OrbitSettings;
			OrbitSettings.NumShots = FMath::Max(1, OrbitNumShots);
			OutPendingAssets->Increment();
			FCaptureVisuals::Orbit({ Asset }, OrbitSettings, /*bDisableShadows=*/true,
				MoveTemp(OnCapture), AssetDir);
		}
		else if (Anim)
		{
			USkeleton* Skel = Anim->GetSkeleton();
			USkeletalMesh* PreviewMesh = Skel ? Skel->GetPreviewMesh() : nullptr;
			if (!PreviewMesh)
			{
				UE_LOG(LogSemanticSearchCapture, Warning,
					TEXT("CaptureVisuals: %s has no preview mesh — skipping."), *AssetName);
				continue;
			}
			OutPendingAssets->Increment();
			const FString MP4Path = FPaths::Combine(AssetDir, AssetName + TEXT(".mp4"));
			auto OnAnimCapture = [OutPendingAssets, MP4Path, AssetName](
				TArray<FCaptureResult>&& Results, const FString& Error) mutable
			{
				if (!Error.IsEmpty())
				{
					UE_LOG(LogSemanticSearchCapture, Warning,
						TEXT("CaptureVisuals: %s animation capture failed: %s"), *AssetName, *Error);
				}
				else
				{
					EncodeCaptureResultsToMP4(Results, MP4Path, /*FPS=*/30);
				}
				OutPendingAssets->Decrement();
			};
			FCaptureVisuals::Animation(PreviewMesh, Anim, 512, MoveTemp(OnAnimCapture));
		}
		else
		{
			OutPendingAssets->Increment();
			FCaptureVisuals::AssetThumbnail(Asset, 512, MoveTemp(OnCapture));
		}
	}
}

// ---------------------------------------------------------------------------
// RunCaptureWithCaptions
// ---------------------------------------------------------------------------

void RunCaptureWithCaptions(
	const TArray<FString>&                             ObjectPaths,
	const FString&                                     BaseDir,
	TSharedPtr<UE::SemanticSearch::IEmbeddingProvider> Provider,
	TSharedRef<FThreadSafeCounter>                     OutPendingAssets,
	int32                                              OrbitNumShots,
	bool                                               bOnlyThumbnail)
{
	// Writes JSON to SaveDir/metadata.json. Captureless — copyable by every async callback.
	auto SaveMetadataJson = [](
		const TSharedPtr<FRunCaptureAssetState>& S,
		const FString&         Caption,
		const TArray<FString>& Keywords,
		const TArray<float>&   Embedding,
		const FString&         ModelVersion)
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("AssetPath"), S->AssetPath);
		Root->SetStringField(TEXT("AssetType"), S->AssetType);

		TArray<TSharedPtr<FJsonValue>> ImagesArr;
		for (const FString& Fn : S->ImageFilenames)
		{
			ImagesArr.Add(MakeShared<FJsonValueString>(Fn));
		}
		Root->SetArrayField(TEXT("Images"), MoveTemp(ImagesArr));

		if (!Caption.IsEmpty())
		{
			Root->SetStringField(TEXT("Caption"), Caption);
			TArray<TSharedPtr<FJsonValue>> KwArr;
			for (const FString& Kw : Keywords)
			{
				KwArr.Add(MakeShared<FJsonValueString>(Kw));
			}
			Root->SetArrayField(TEXT("Keywords"), MoveTemp(KwArr));
		}

		if (!Embedding.IsEmpty())
		{
			Root->SetStringField(TEXT("EmbeddingModelVersion"), ModelVersion);
			Root->SetNumberField(TEXT("EmbeddingDimension"), (double)Embedding.Num());
			TArray<TSharedPtr<FJsonValue>> EmbArr;
			for (float V : Embedding)
			{
				EmbArr.Add(MakeShared<FJsonValueNumber>(V));
			}
			Root->SetArrayField(TEXT("Embedding"), MoveTemp(EmbArr));
		}

		FString JsonStr;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
		FJsonSerializer::Serialize(Root, Writer);

		const FString JsonPath = FPaths::Combine(S->SaveDir, TEXT("metadata.json"));
		if (FFileHelper::SaveStringToFile(JsonStr, *JsonPath))
		{
			UE_LOG(LogSemanticSearchCapture, Display,
				TEXT("CaptureVisuals: saved %s"), *JsonPath);
		}
		else
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("CaptureVisuals: failed to write %s (disk full, path too long, or permission denied)"),
				*JsonPath);
		}
	};

	// Runs caption → embedding → SaveMetadataJson, then calls OnDone.
	// OnDone is called exactly once (success or failure).
	auto RunCaptionChain = [Provider, SaveMetadataJson](
		const TSharedPtr<FRunCaptureAssetState>& S,
		TArray<FCaptureResult>&& Results,
		TFunction<void()> OnDone)
	{
		if (!Provider.IsValid())
		{
			SaveMetadataJson(S, {}, {}, {}, {});
			OnDone();
			return;
		}

		UE::SemanticSearch::FCaptionRequest CaptionRequest;
		CaptionRequest.AssetPath = S->AssetPath;
		CaptionRequest.AssetType = S->AssetType;
		for (FCaptureResult& R : Results)
		{
			CaptionRequest.AssetMedia.Add(MoveTemp(R.Media));
		}

		Provider->GenerateCaptionAsync(
			MoveTemp(CaptionRequest),
			[S, Provider, SaveMetadataJson, OnDone = MoveTemp(OnDone)](
				UE::SemanticSearch::FCaptionResponse&& CaptionResponse) mutable
			{
				if (!CaptionResponse.ErrorMessage.IsEmpty())
				{
					UE_LOG(LogSemanticSearchCapture, Warning,
						TEXT("CaptureVisuals: %s caption failed: %s"),
						*S->AssetName, *CaptionResponse.ErrorMessage);
					SaveMetadataJson(S, {}, {}, {}, {});
					OnDone();
					return;
				}

				UE_LOG(LogSemanticSearchCapture, Display,
					TEXT("CaptureVisuals: %s caption: %s"),
					*S->AssetName, *CaptionResponse.Caption);

				FString Caption          = MoveTemp(CaptionResponse.Caption);
				TArray<FString> Keywords = MoveTemp(CaptionResponse.Keywords);

				Provider->GenerateEmbeddingAsync(
					Caption,
					[S, SaveMetadataJson, Caption, Keywords = MoveTemp(Keywords),
					 OnDone = MoveTemp(OnDone)](
						UE::SemanticSearch::FEmbeddingResponse&& EmbeddingResponse) mutable
					{
						if (!EmbeddingResponse.ErrorMessage.IsEmpty())
						{
							UE_LOG(LogSemanticSearchCapture, Warning,
								TEXT("CaptureVisuals: %s embedding failed: %s"),
								*S->AssetName, *EmbeddingResponse.ErrorMessage);
							SaveMetadataJson(S, Caption, Keywords, {}, {});
							OnDone();
							return;
						}

						UE_LOG(LogSemanticSearchCapture, Display,
							TEXT("CaptureVisuals: %s embedding %d dims, model=%s"),
							*S->AssetName,
							EmbeddingResponse.Embedding.Num(),
							*EmbeddingResponse.ModelVersion);

						SaveMetadataJson(S, Caption, Keywords,
							EmbeddingResponse.Embedding, EmbeddingResponse.ModelVersion);
						OnDone();
					},
					/*RequestOwner=*/nullptr);
			},
			/*RequestOwner=*/nullptr);
	};

	for (int32 AssetIdx = 0; AssetIdx < ObjectPaths.Num(); ++AssetIdx)
	{
		UObject* Asset = LoadObject<UObject>(nullptr, *ObjectPaths[AssetIdx]);
		if (!Asset)
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("CaptureVisuals: could not load '%s' — skipping."),
				*ObjectPaths[AssetIdx]);
			continue;
		}

		const FAssetData AssetData(Asset);
		const FString AssetName = AssetData.AssetName.ToString();

		const bool bIsStaticMesh = Cast<UStaticMesh>(Asset)     != nullptr;
		const bool bIsSkelMesh   = Cast<USkeletalMesh>(Asset)   != nullptr;
		const bool bIsAnimation  = Cast<UAnimationAsset>(Asset) != nullptr;

		// --OnlyThumbnail or unsupported types (materials, etc.) — package thumbnail + rendered thumbnail, then caption.
		if (bOnlyThumbnail || (!bIsStaticMesh && !bIsSkelMesh && !bIsAnimation))
		{
			const FString AssetPath    = AssetData.GetObjectPathString();
			const FString AssetType    = AssetData.AssetClassPath.ToString();
			const FString AssetSubdir  = FString::Printf(TEXT("Asset_%d_%s"), AssetIdx, *AssetName);
			const FString ThumbSaveDir = FPaths::Combine(BaseDir, AssetSubdir, TEXT("thumbnail"));
			IFileManager::Get().MakeDirectory(*ThumbSaveDir, /*Tree=*/true);

			OutPendingAssets->Increment();

			auto S = MakeShared<FRunCaptureAssetState>();
			S->SaveDir   = ThumbSaveDir;
			S->AssetName = AssetName;
			S->AssetPath = AssetPath;
			S->AssetType = AssetType;

			// Synchronously grab the cached package thumbnail; combined with the rendered
			// thumbnail below so the captioner sees both versions.
			TArray<FCaptureResult> PkgResults;
			{
				UE::SemanticSearch::FAssetMedia PkgMedia;
				FString PkgError;
				if (UE::SemanticSearch::LoadPackageThumbnail(AssetData, PkgMedia, PkgError))
				{
					FCaptureResult R;
					R.Media = MoveTemp(PkgMedia);
					PkgResults.Add(MoveTemp(R));
				}
				else
				{
					UE_LOG(LogSemanticSearchCapture, Verbose,
						TEXT("CaptureVisuals: %s package thumbnail unavailable: %s"),
						*AssetName, *PkgError);
				}
			}

			TStrongObjectPtr<UObject> StrongFallback(Asset);
			FCaptureVisuals::AssetThumbnail(Asset, 512,
				[S, RunCaptionChain, StrongFallback, OutPendingAssets,
				 PkgResults = MoveTemp(PkgResults)](
					TArray<FCaptureResult>&& Results,
					const FString& InError) mutable
				{
					if (!InError.IsEmpty())
					{
						UE_LOG(LogSemanticSearchCapture, Warning,
							TEXT("CaptureVisuals: %s rendered thumbnail failed: %s"),
							*S->AssetName, *InError);
						// Even when both the rendered thumbnail failed AND there is no
						// package thumbnail fallback, still drive RunCaptionChain with
						// the (empty) results so SaveMetadataJson writes a metadata.json
						// — other failure paths in this file (caption / embedding
						// failures) all reach SaveMetadataJson with partial fields, so a
						// total thumbnail failure should not be the one case that
						// silently produces no file. Batch aggregation expects every
						// dispatched asset to leave a metadata file behind.
						if (!PkgResults.IsEmpty())
						{
							SaveCaptureResults(PkgResults, S->SaveDir, S->ImageFilenames);
						}
						RunCaptionChain(S, MoveTemp(PkgResults), [OutPendingAssets]() {
							OutPendingAssets->Decrement();
						});
						return;
					}
					// Prepend package thumbnail so the captioner sees both.
					TArray<FCaptureResult> Combined = MoveTemp(PkgResults);
					Combined.Append(MoveTemp(Results));
					SaveCaptureResults(Combined, S->SaveDir, S->ImageFilenames);
					RunCaptionChain(S, MoveTemp(Combined), [OutPendingAssets]() {
						OutPendingAssets->Decrement();
					});
				});
			continue;
		}

		const FString AssetPath    = AssetData.GetObjectPathString();
		const FString AssetType    = AssetData.AssetClassPath.ToString();
		const FString AssetSubdir  = FString::Printf(TEXT("Asset_%d_%s"), AssetIdx, *AssetName);
		const FString ThumbSaveDir = FPaths::Combine(BaseDir, AssetSubdir, TEXT("thumbnail"));
		const FString OrbitSaveDir = FPaths::Combine(BaseDir, AssetSubdir, TEXT("orbit"));
		IFileManager::Get().MakeDirectory(*ThumbSaveDir, /*Tree=*/true);
		IFileManager::Get().MakeDirectory(*OrbitSaveDir, /*Tree=*/true);

		// --- Resolve orbit/animation chain ---
		// Built before the thumbnail chain so OnThumbnailDone can capture it directly.

		USkeletalMesh* AnimPreviewMesh = nullptr;
		if (bIsAnimation)
		{
			UAnimationAsset* Anim = Cast<UAnimationAsset>(Asset);
			USkeleton* Skel = Anim ? Anim->GetSkeleton() : nullptr;
			AnimPreviewMesh = Skel ? Skel->GetPreviewMesh() : nullptr;
			if (!AnimPreviewMesh)
			{
				UE_LOG(LogSemanticSearchCapture, Warning,
					TEXT("CaptureVisuals: %s skeleton has no preview mesh — animation capture skipped."),
					*AssetName);
			}
		}

		TStrongObjectPtr<UObject>       StrongAsset(Asset);
		TStrongObjectPtr<USkeletalMesh> StrongAnimMesh(AnimPreviewMesh);

		// StartOrbit is null when there is no orbit/animation chain.
		TFunction<void()> StartOrbit;
		if (!bIsAnimation || AnimPreviewMesh)
		{
			StartOrbit = [
				StrongAsset, StrongAnimMesh,
				AssetPath, AssetType, AssetName,
				OrbitSaveDir, OutPendingAssets, RunCaptionChain,
				bIsAnimation, OrbitNumShots]() mutable
			{
				UObject*       OrbitAsset  = StrongAsset.Get();
				USkeletalMesh* AnimMesh    = StrongAnimMesh.Get();

				if (!OrbitAsset || (bIsAnimation && !AnimMesh))
				{
					UE_LOG(LogSemanticSearchCapture, Warning,
						TEXT("CaptureVisuals: orbit/anim asset GC'd before chain start — skipping."));
					OutPendingAssets->Decrement();
					return;
				}

				auto S = MakeShared<FRunCaptureAssetState>();
				S->SaveDir   = OrbitSaveDir;
				S->AssetName = AssetName;
				S->AssetPath = AssetPath;
				S->AssetType = AssetType;

				auto OnCaptureComplete = [S, RunCaptionChain, OutPendingAssets](
					TArray<FCaptureResult>&& Results,
					const FString& InError)
				{
					if (!InError.IsEmpty())
					{
						UE_LOG(LogSemanticSearchCapture, Warning,
							TEXT("CaptureVisuals: %s orbit failed: %s"),
							*S->AssetName, *InError);
						OutPendingAssets->Decrement();
						return;
					}

					SaveCaptureResults(Results, S->SaveDir, S->ImageFilenames);
					RunCaptionChain(S, MoveTemp(Results), [OutPendingAssets]() {
						OutPendingAssets->Decrement();
					});
				};

				if (bIsAnimation)
				{
					constexpr int32 AnimResolution = 512;
					FCaptureVisuals::Animation(
						AnimMesh, Cast<UAnimationAsset>(OrbitAsset), AnimResolution,
						MoveTemp(OnCaptureComplete));
				}
				else
				{
					FOrbitSettings OrbitSettings;
					OrbitSettings.NumShots = FMath::Max(1, OrbitNumShots);
					FCaptureVisuals::Orbit(
						{ OrbitAsset }, OrbitSettings, /*bDisableShadows=*/true,
						MoveTemp(OnCaptureComplete),
						OrbitSaveDir);
				}
			};
		}

		// One increment covers both chains; the last chain to finish decrements.
		OutPendingAssets->Increment();

		// --- Thumbnail chain (cached package thumbnail, works headlessly) ---
		{
			auto S = MakeShared<FRunCaptureAssetState>();
			S->SaveDir   = ThumbSaveDir;
			S->AssetName = AssetName;
			S->AssetPath = AssetPath;
			S->AssetType = AssetType;

			UE::SemanticSearch::FAssetMedia ThumbMedia;
			FString ThumbError;
			const bool bThumbOk = UE::SemanticSearch::LoadPackageThumbnail(AssetData, ThumbMedia, ThumbError);

			if (!bThumbOk)
			{
				UE_LOG(LogSemanticSearchCapture, Warning,
					TEXT("CaptureVisuals: %s package thumbnail unavailable: %s"),
					*S->AssetName, ThumbError.IsEmpty() ? TEXT("No thumbnail available") : *ThumbError);
				// No package thumbnail, but still run the orbit/anim chain.
				if (StartOrbit)
				{
					FTSTicker::GetCoreTicker().AddTicker(
						FTickerDelegate::CreateLambda([StartOrbit = MoveTemp(StartOrbit)](float) mutable
						{
							StartOrbit();
							return false;
						}));
				}
				else
				{
					OutPendingAssets->Decrement();
				}
			}
			else
			{
				FCaptureResult ThumbResult;
				ThumbResult.Media = MoveTemp(ThumbMedia);
				TArray<FCaptureResult> ThumbResults;
				ThumbResults.Add(MoveTemp(ThumbResult));

				SaveCaptureResults(ThumbResults, S->SaveDir, S->ImageFilenames);

				// OnThumbnailDone: schedule orbit (dispatched after thumbnail HTTP to avoid
				// contention), or decrement directly if there is no orbit chain.
				TFunction<void()> OnThumbnailDone;
				if (StartOrbit)
				{
					OnThumbnailDone = [StartOrbit = MoveTemp(StartOrbit)]()
					{
						FTSTicker::GetCoreTicker().AddTicker(
							FTickerDelegate::CreateLambda([StartOrbit](float) mutable
							{
								StartOrbit();
								return false;
							}));
					};
				}
				else
				{
					OnThumbnailDone = [OutPendingAssets]() { OutPendingAssets->Decrement(); };
				}

				RunCaptionChain(S, MoveTemp(ThumbResults), MoveTemp(OnThumbnailDone));
			}
		}
	}
}

// ---------------------------------------------------------------------------
// SemanticSearch.CaptureVisuals.CaptureSelectedAssets command
// ---------------------------------------------------------------------------

static FAutoConsoleCommand GRunCaptureCmd(
	TEXT("SemanticSearch.CaptureVisuals.CaptureSelectedAssets"),
	TEXT("Captures Content Browser selection and optionally captions + embeds the results.\n"
	     "Flags (may be combined):\n"
	     "  --WithCaption        Enable captioning, embedding, and JSON output\n"
	     "  --Headless           Spawn a child commandlet process instead of running in-editor\n"
	     "  --OnlyThumbnail      Use AssetThumbnail instead of orbit/animation for all asset types\n"
	     "  --OrbitNumShots <N>  Number of orbit shots per asset (default 2, ignored with --OnlyThumbnail)\n"
	     "  --Assets=a,b,c       Comma-separated asset object paths; bypasses Content Browser selection\n"
	     "                       (useful for scripted batch captures)\n"
	     "Examples:\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets --WithCaption\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets --OnlyThumbnail --WithCaption\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets --Headless\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets --Headless --WithCaption\n"
	     "  SemanticSearch.CaptureVisuals.CaptureSelectedAssets --OrbitNumShots 4\n"
	     "Output: <Project>/Saved/SemanticSearchCapture/<timestamp>/Asset_N_<name>/"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const bool bWithCaption   = Args.Contains(TEXT("--WithCaption"));
			const bool bHeadless      = Args.Contains(TEXT("--Headless"));
			const bool bOnlyThumbnail = Args.Contains(TEXT("--OnlyThumbnail"));

			int32 OrbitNumShots = 2;
			for (int32 i = 0; i + 1 < Args.Num(); ++i)
			{
				if (Args[i].Equals(TEXT("--OrbitNumShots"), ESearchCase::IgnoreCase))
				{
					OrbitNumShots = FMath::Max(1, FCString::Atoi(*Args[i + 1]));
					break;
				}
			}

			// Allow `--Assets=path1,path2,...` to bypass Content Browser selection for
			// scripted/batch captures (e.g. sweep.py). Comma-separated full object paths.
			TArray<FString> ExplicitObjectPaths;
			for (const FString& Arg : Args)
			{
				const FString Prefix = TEXT("--Assets=");
				if (Arg.StartsWith(Prefix))
				{
					Arg.RightChop(Prefix.Len()).ParseIntoArray(ExplicitObjectPaths, TEXT(","), true);
					break;
				}
			}

			TArray<FAssetData> SelectedAssets;
			if (!ExplicitObjectPaths.IsEmpty())
			{
				IAssetRegistry& AssetRegistry =
					FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
				for (const FString& Path : ExplicitObjectPaths)
				{
					FAssetData Data = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(Path));
					if (Data.IsValid())
					{
						SelectedAssets.Add(MoveTemp(Data));
					}
					else
					{
						UE_LOG(LogSemanticSearchCapture, Warning,
							TEXT("CaptureVisuals: --Assets entry '%s' not found in AssetRegistry."), *Path);
					}
				}
			}
			else
			{
				FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser")
					.Get().GetSelectedAssets(SelectedAssets);
			}
			if (SelectedAssets.IsEmpty())
			{
				UE_LOG(LogSemanticSearchCapture, Warning,
					TEXT("CaptureVisuals: no assets selected (Content Browser empty and no --Assets= flag)."));
				return;
			}

			if (bHeadless)
			{
				// Write CB selection to assets.txt and spawn a commandlet child process.
				TArray<FString> Lines;
				for (const FAssetData& A : SelectedAssets)
					Lines.Add(A.GetObjectPathString());

				const FString AssetListPath = FPaths::Combine(
					FPaths::ProjectSavedDir(), TEXT("SemanticSearchCapture"), TEXT("assets.txt"));
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(AssetListPath), /*Tree=*/true);
				if (!FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")), *AssetListPath))
				{
					UE_LOG(LogSemanticSearchCapture, Error,
						TEXT("CaptureVisuals: failed to write asset list to %s"), *AssetListPath);
					return;
				}
				UE_LOG(LogSemanticSearchCapture, Display,
					TEXT("CaptureVisuals: wrote %d asset(s) to %s"), Lines.Num(), *AssetListPath);

				FString ExePath = FPlatformProcess::ExecutablePath();
				ExePath.ReplaceInline(TEXT("UnrealEditor"), TEXT("UnrealEditor-Cmd"), ESearchCase::CaseSensitive);
				if (!FPaths::FileExists(ExePath))
				{
					UE_LOG(LogSemanticSearchCapture, Warning,
						TEXT("CaptureVisuals: UnrealEditor-Cmd not found at %s, using current executable."), *ExePath);
					ExePath = FPlatformProcess::ExecutablePath();
				}

				const FString ProjectPath      = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
				const FString AbsAssetListPath = FPaths::ConvertRelativePathToFull(AssetListPath);

				const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S"));
				const FString OutputDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SemanticSearchCapture"), Timestamp);
				UE_LOG(LogSemanticSearchCapture, Display,
					TEXT("CaptureVisuals: images will be stored in %s"), *OutputDir);

				FString ExtraCmds;
				if (const IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("SemanticSearch.CaptureVisuals.Debug")))
				{
					if (CV->GetInt() != 0)
						ExtraCmds = TEXT(" -ExecCmds=\"SemanticSearch.CaptureVisuals.Debug 1\"");
				}

				const FString CaptionFlag   = bWithCaption   ? TEXT(" -WithCaption")   : TEXT("");
				const FString ThumbnailFlag = bOnlyThumbnail ? TEXT(" -OnlyThumbnail") : TEXT("");
				// Commandlet flags use single-dash (-WithCaption, -OnlyThumbnail, -OrbitNumShots) for FParse compatibility.
				const FString CmdArgs = FString::Printf(
					TEXT("\"%s\" -run=SemanticSearchCapture -AssetList=\"%s\"%s%s -OrbitNumShots=%d -Timestamp=%s -AllowCommandletRendering -stdout -fullstdoutlogoutput%s"),
					*ProjectPath, *AbsAssetListPath, *CaptionFlag, *ThumbnailFlag, OrbitNumShots, *Timestamp, *ExtraCmds);

				UE_LOG(LogSemanticSearchCapture, Display,
					TEXT("CaptureVisuals: launching %s %s"), *ExePath, *CmdArgs);

				uint32 ProcessID = 0;
				FProcHandle Handle = FPlatformProcess::CreateProc(
					*ExePath, *CmdArgs,
					/*bLaunchDetached=*/true, /*bLaunchHidden=*/false, /*bLaunchReallyHidden=*/false,
					&ProcessID, 0, nullptr, nullptr);

				if (Handle.IsValid())
				{
					UE_LOG(LogSemanticSearchCapture, Display,
						TEXT("CaptureVisuals: commandlet started (PID=%u)."), ProcessID);
					FPlatformProcess::CloseProc(Handle);
				}
				else
				{
					UE_LOG(LogSemanticSearchCapture, Error,
						TEXT("CaptureVisuals: failed to launch commandlet. Run manually:\n  %s %s"),
						*ExePath, *CmdArgs);
				}
				return;
			}

			// In-editor path.
			TArray<FString> ObjectPaths;
			for (const FAssetData& A : SelectedAssets)
				ObjectPaths.Add(A.GetObjectPathString());

			const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S"));
			const FString BaseDir   = FPaths::Combine(
				FPaths::ProjectSavedDir(), TEXT("SemanticSearchCapture"), Timestamp);
			IFileManager::Get().MakeDirectory(*BaseDir, /*Tree=*/true);

			UE_LOG(LogSemanticSearchCapture, Display,
				TEXT("CaptureVisuals: saving results to %s"), *BaseDir);

			TSharedRef<FThreadSafeCounter> Ignored = MakeShared<FThreadSafeCounter>();
			if (bWithCaption)
			{
				TSharedPtr<UE::SemanticSearch::IEmbeddingProvider> Provider =
					UE::SemanticSearch::ISemanticSearchModule::Get().GetEmbeddingProvider();
				if (!Provider.IsValid())
				{
					UE_LOG(LogSemanticSearchCapture, Warning,
						TEXT("CaptureVisuals: no embedding provider — caption and embedding will be skipped."));
				}
				RunCaptureWithCaptions(ObjectPaths, BaseDir, Provider, Ignored, OrbitNumShots, bOnlyThumbnail);
			}
			else
			{
				RunCaptureOnly(ObjectPaths, BaseDir, Ignored, OrbitNumShots, bOnlyThumbnail);
			}
		}));
