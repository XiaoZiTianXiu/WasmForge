// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasAssetPlan.h"

#include "UnrealCanvasExternalNames.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Containers/Map.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/SharedPointer.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasInstall"

namespace UE::UnrealCanvasBridge
{
	namespace
	{
		/** The one asset the plugin itself needs to locate after installing. */
		const TCHAR* FfmpegAssetId = TEXT("ffmpeg");

		FString Quoted(const FString& Value)
		{
			return FString::Printf(TEXT("\"%s\""), *Value);
		}

		FString JoinLabels(const TArray<FString>& Labels)
		{
			return FString::Join(Labels, TEXT(", "));
		}

		/** install-assets.py's shared-scope root when --shared-root is absent. */
		FString DefaultSharedRoot(const FString& LocalRoot)
		{
			return LocalRoot.IsEmpty() ? FString() : FPaths::Combine(LocalRoot, TEXT("AIModels"));
		}

		/** install-assets.py's marker_path: written once an item's payload is in place. */
		FString MarkerPath(const FString& Root, const FString& Id)
		{
			return FPaths::Combine(Root, UE::UnrealCanvas::ExternalNames::AssetMarkerFolderName, Id + TEXT(".json"));
		}

		/** The digest a marker records, or empty when it records none or cannot be read. */
		FString ReadMarkerSha256(const FString& Path)
		{
			FString Json;
			if (!FFileHelper::LoadFileToString(Json, *Path))
			{
				return FString();
			}

			TSharedPtr<FJsonObject> Object;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			FString Sha256;
			if (FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid())
			{
				Object->TryGetStringField(TEXT("sha256"), Sha256);
			}
			return Sha256;
		}
	}

	TArray<FString> FilterSelection(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FString& PlatformKey)
	{
		TArray<FString> Result;
		Result.Reserve(FMath::Min(SelectedIds.Num(), Manifest.Assets.Num()));

		for (const FUnrealCanvasAssetItem& Item : Manifest.Assets)
		{
			// Dropping items with no descriptor here, rather than letting the script
			// skip them, keeps the failure accounting honest: anything that survives
			// this filter is something we expect to find on disk afterwards.
			if (SelectedIds.Contains(Item.Id) && Item.FindPlatform(PlatformKey))
			{
				Result.Add(Item.Id);
			}
		}
		return Result;
	}

	TArray<FString> SelectAssetsToDownload(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FUnrealCanvasAssetInvocationParams& Params)
	{
		TArray<FString> Result;
		IFileManager& FileManager = IFileManager::Get();

		for (const FString& Id : SelectedIds)
		{
			const FUnrealCanvasAssetItem* Item = Manifest.FindAsset(Id);
			const FUnrealCanvasAssetPlatform* Platform = Item ? Item->FindPlatform(Params.PlatformKey) : nullptr;
			if (!Platform)
			{
				continue;
			}

			const FString Root = ResolveAssetRoot(*Item, Params.LocalRoot, Params.SharedRoot);
			const FString Dest = FPaths::Combine(Root, Platform->Dest);
			if (Root.IsEmpty() || (!FileManager.FileExists(*Dest) && !FileManager.DirectoryExists(*Dest)))
			{
				Result.Add(Id);
				continue;
			}

			// The runner replaces only what it wrote itself, and only when the manifest
			// now pins a different payload. It hashes a file to decide; this trusts the
			// marker, and a marker with no readable digest counts as different.
			const FString Marker = MarkerPath(Root, Id);
			if (FileManager.FileExists(*Marker)
				&& !ReadMarkerSha256(Marker).Equals(Platform->Sha256, ESearchCase::IgnoreCase))
			{
				Result.Add(Id);
			}
		}
		return Result;
	}

	TArray<FUnrealCanvasAssetChoice> MakeAssetChoices(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& OfferedIds,
		const FString& PlatformKey)
	{
		TArray<FUnrealCanvasAssetChoice> Choices;

		// Keyed apart from Choices' ids: an item of its own takes the item's id, which
		// may also be a group's, and must not take that group's items in.
		TMap<FString, int32> GroupChoiceIndices;

		for (const FString& Id : FilterSelection(Manifest, OfferedIds, PlatformKey))
		{
			const FUnrealCanvasAssetItem* Item = Manifest.FindAsset(Id);
			const FUnrealCanvasAssetPlatform* Platform = Item ? Item->FindPlatform(PlatformKey) : nullptr;
			if (!Platform)
			{
				continue;
			}

			const FUnrealCanvasAssetGroup* Group = Item->Group.IsEmpty() ? nullptr : Manifest.FindAssetGroup(Item->Group);
			const int32* ExistingIndex = Group ? GroupChoiceIndices.Find(Group->Id) : nullptr;
			FUnrealCanvasAssetChoice* Choice = ExistingIndex ? &Choices[*ExistingIndex] : nullptr;
			if (!Choice)
			{
				const int32 NewIndex = Choices.AddDefaulted();
				if (Group)
				{
					GroupChoiceIndices.Add(Group->Id, NewIndex);
				}
				Choice = &Choices[NewIndex];
				Choice->Id = Group ? Group->Id : Item->Id;
				Choice->Label = Group ? Group->Label : Item->Label;
				Choice->Summary = Group ? Group->Summary : Item->Summary;
				Choice->InfoUrl = Group ? Group->InfoUrl : FString();
			}

			Choice->ItemIds.Add(Id);
			// Clamped as MakeDownloadItems does: the size is a hint the parser does not validate.
			Choice->Size += FMath::Max<int64>(0, Platform->Size);
		}
		return Choices;
	}

	bool WasChoiceDeclined(const FUnrealCanvasAssetChoice& Choice, const TArray<FString>& DeclinedIds)
	{
		// All rather than any: an item a group gains in a later release is news the
		// user has not turned down yet.
		return Choice.ItemIds.Num() > 0 && Algo::AllOf(Choice.ItemIds,
			[&DeclinedIds](const FString& Id) { return DeclinedIds.Contains(Id); });
	}

	void UpdateDeclinedAssetIds(
		TArray<FString>& DeclinedIds,
		const TArray<FUnrealCanvasAssetChoice>& Choices,
		const TArray<FString>& SelectedIds)
	{
		for (const FUnrealCanvasAssetChoice& Choice : Choices)
		{
			const bool bSelected = Algo::AnyOf(Choice.ItemIds,
				[&SelectedIds](const FString& Id) { return SelectedIds.Contains(Id); });
			for (const FString& Id : Choice.ItemIds)
			{
				if (bSelected)
				{
					DeclinedIds.Remove(Id);
				}
				else
				{
					DeclinedIds.AddUnique(Id);
				}
			}
		}
	}

	TArray<FUnrealCanvasAssetDownloadItem> MakeDownloadItems(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FString& PlatformKey)
	{
		TArray<FUnrealCanvasAssetDownloadItem> Items;
		for (const FString& Id : FilterSelection(Manifest, SelectedIds, PlatformKey))
		{
			const FUnrealCanvasAssetItem* Item = Manifest.FindAsset(Id);
			const FUnrealCanvasAssetPlatform* Platform = Item ? Item->FindPlatform(PlatformKey) : nullptr;

			FUnrealCanvasAssetDownloadItem& DownloadItem = Items.AddDefaulted_GetRef();
			DownloadItem.Id = Id;
			DownloadItem.Label = Item ? Item->Label : Id;
			// Clamped as the consent dialog does: the size is a hint the parser does not validate.
			DownloadItem.Size = Platform ? FMath::Max<int64>(0, Platform->Size) : 0;
		}
		return Items;
	}

	void ApplyDownloadProgress(TArray<FUnrealCanvasAssetDownloadItem>& Items, float RunProgress, const FString& Message)
	{
		using EState = FUnrealCanvasAssetDownloadItem::EState;

		// install-assets.py's ProgressReporter verbs. Its final bare "Installed" names no
		// item: it stands past the last one, as the runner has been through them all.
		FString Label;
		bool bItemDone = false;
		bool bRunDone = false;
		if (Message == TEXT("Installed"))
		{
			bRunDone = true;
		}
		else if (Message.StartsWith(TEXT("Starting ")))
		{
			Label = Message.RightChop(9);
		}
		else if (Message.StartsWith(TEXT("Downloading ")))
		{
			Label = Message.RightChop(12);
		}
		else if (Message.StartsWith(TEXT("Installed ")))
		{
			Label = Message.RightChop(10);
			bItemDone = true;
		}

		// The lines carry a label, not an id, and labels need not be unique. The runner
		// never returns to an item it has settled, so the line is the first open one's.
		const int32 Current = bRunDone ? Items.Num()
			: Label.IsEmpty() ? INDEX_NONE
			: Items.IndexOfByPredicate([&Label](const FUnrealCanvasAssetDownloadItem& Item)
			{
				return Item.Label == Label && (Item.State == EState::Waiting || Item.State == EState::Downloading);
			});
		if (Current == INDEX_NONE)
		{
			return;
		}

		for (int32 Index = 0; Index < Current; ++Index)
		{
			FUnrealCanvasAssetDownloadItem& Earlier = Items[Index];
			if (Earlier.State == EState::Downloading)
			{
				Earlier.State = EState::Installed;
				Earlier.Progress = 1.0f;
			}
			else if (Earlier.State == EState::Waiting)
			{
				Earlier.State = EState::Skipped;
			}
		}

		if (!Items.IsValidIndex(Current))
		{
			return;
		}
		FUnrealCanvasAssetDownloadItem& Item = Items[Current];
		if (bItemDone)
		{
			Item.State = EState::Installed;
			Item.Progress = 1.0f;
			return;
		}
		Item.State = EState::Downloading;

		// The run's bytes so far, less the items it has finished, is this item's share,
		// which is how the runner itself adds them up.
		int64 TotalBytes = 0;
		int64 FinishedBytes = 0;
		for (const FUnrealCanvasAssetDownloadItem& Each : Items)
		{
			TotalBytes += Each.Size;
			if (Each.State == EState::Installed)
			{
				FinishedBytes += Each.Size;
			}
		}
		const double ItemBytes = static_cast<double>(RunProgress) * static_cast<double>(TotalBytes)
			- static_cast<double>(FinishedBytes);
		Item.Progress = Item.Size > 0
			? FMath::Clamp(static_cast<float>(ItemBytes / static_cast<double>(Item.Size)), 0.0f, 1.0f)
			: 0.0f;
	}

	void FinishDownloadItems(TArray<FUnrealCanvasAssetDownloadItem>& Items, const TArray<FString>& FailedIds, bool bRunSucceeded)
	{
		using EState = FUnrealCanvasAssetDownloadItem::EState;

		for (FUnrealCanvasAssetDownloadItem& Item : Items)
		{
			if (FailedIds.Contains(Item.Id))
			{
				Item.State = EState::Failed;
			}
			else if (Item.State == EState::Downloading)
			{
				Item.State = bRunSucceeded ? EState::Installed : EState::Failed;
				Item.Progress = bRunSucceeded ? 1.0f : Item.Progress;
			}
			else if (Item.State == EState::Waiting)
			{
				Item.State = bRunSucceeded ? EState::Skipped : EState::Failed;
			}
		}
	}

	FUnrealCanvasAssetInvocation BuildAssetInvocation(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FUnrealCanvasAssetInvocationParams& Params)
	{
		FUnrealCanvasAssetInvocation Invocation;

		const TArray<FString> Installable = FilterSelection(Manifest, SelectedIds, Params.PlatformKey);
		if (Installable.Num() == 0)
		{
			return Invocation;
		}

		Invocation.ScriptPath = FPaths::Combine(
			Params.BuildsRoot, Params.VersionFolder, TEXT("Scripts"), TEXT("install-assets.py"));

		FString Args = Quoted(Invocation.ScriptPath);
		Args += TEXT(" --manifest ") + Quoted(Params.ManifestPath);
		Args += TEXT(" --local-root ") + Quoted(Params.LocalRoot);

		if (!Params.SharedRoot.IsEmpty())
		{
			Args += TEXT(" --shared-root ") + Quoted(Params.SharedRoot);
		}

		Args += TEXT(" --only ") + Quoted(FString::Join(Installable, TEXT(",")));
		Args += TEXT(" --platform ") + Quoted(Params.PlatformKey);

		Invocation.Args = MoveTemp(Args);
		Invocation.bSkip = false;
		return Invocation;
	}

	FText DescribeAssetExitCode(int32 ExitCode, const TArray<FString>& FailedLabels)
	{
		switch (ExitCode)
		{
		case EUnrealCanvasAssetExit::Ok:
			return FText::GetEmpty();

		case EUnrealCanvasAssetExit::DigestMismatch:
			// Deliberately does not mention p4 sync. The digest that failed belongs
			// to an upstream download, so sending the user to re-sync their
			// workspace would send them to fix something that is not broken.
			return LOCTEXT("AssetDigestMismatch",
				"An optional Unreal Canvas component was downloaded but did not match its expected "
				"checksum, so it was discarded. Unreal Canvas is installed and will run without it.");

		case EUnrealCanvasAssetExit::ManifestMalformed:
			return LOCTEXT("AssetManifestMalformed",
				"The optional-components list could not be read (internal error). "
				"Unreal Canvas is installed and will run without them. Please report this with the log.");

		case EUnrealCanvasAssetExit::DownloadFailed:
			return LOCTEXT("AssetDownloadFailed",
				"Unreal Canvas's optional components could not be downloaded. Check your network "
				"connection and retry. Unreal Canvas is installed and will run without them.");

		case EUnrealCanvasAssetExit::DiskFailed:
			return LOCTEXT("AssetDiskFailed",
				"Unreal Canvas's optional components could not be written to disk. Check free space "
				"and retry. Unreal Canvas is installed and will run without them.");

		case EUnrealCanvasAssetExit::Partial:
			return FText::Format(
				LOCTEXT("AssetPartial",
					"Some optional Unreal Canvas components were not installed: {0}. "
					"Unreal Canvas is installed and will run without them."),
				FText::FromString(JoinLabels(FailedLabels)));

		case EUnrealCanvasAssetExit::Usage:
			return LOCTEXT("AssetBadInvocation",
				"The optional-component installer was invoked incorrectly (internal error). "
				"Unreal Canvas is installed and will run without them. Please report this with the log.");

		default:
			return FText::Format(
				LOCTEXT("AssetUnknownFailure",
					"Installing Unreal Canvas's optional components failed (exit code {0}). "
					"Unreal Canvas is installed and will run without them."),
				FText::AsNumber(ExitCode));
		}
	}

	TArray<FString> ParseFailedAssetIds(const FString& Output, const TArray<FString>& CandidateIds)
	{
		TArray<FString> Failed;

		TArray<FString> Lines;
		Output.ParseIntoArrayLines(Lines);

		for (const FString& CandidateId : CandidateIds)
		{
			// Anchored on the runner's exact "error: <id>: " shape rather than a bare
			// substring search, so an id appearing inside a reason (a URL, a path, the
			// name of a different item) cannot be read as a failure of its own.
			const FString Marker = FString::Printf(TEXT("error: %s: "), *CandidateId);
			// Case-sensitively, because ids differing only in case are distinct ids.
			const bool bNamed = Lines.ContainsByPredicate([&Marker](const FString& Line)
				{ return Line.TrimStart().StartsWith(Marker, ESearchCase::CaseSensitive); });

			if (bNamed)
			{
				Failed.Add(CandidateId);
			}
		}
		return Failed;
	}

	FString BuildFfmpegArgument(const FString& FfmpegPath, bool bServerSupportsFfmpegPath)
	{
		if (!bServerSupportsFfmpegPath || FfmpegPath.IsEmpty())
		{
			return FString();
		}

		// Dest and Keep were validated by the manifest parser, but the root also
		// comes from user settings. Do not let it escape the quoted argument.
		for (const TCHAR Char : FfmpegPath)
		{
			if (Char == TEXT('"') || Char < TEXT(' ') || Char == TCHAR(0x7F))
			{
				return FString();
			}
		}

		return FPaths::FileExists(FfmpegPath)
			? TEXT(" --ffmpeg-path ") + Quoted(FfmpegPath)
			: FString();
	}

	FString ResolveAssetRoot(const FUnrealCanvasAssetItem& Item, const FString& LocalRoot, const FString& SharedRoot)
	{
		if (Item.Scope != TEXT("shared"))
		{
			return LocalRoot;
		}
		if (!SharedRoot.IsEmpty())
		{
			return SharedRoot;
		}
		return DefaultSharedRoot(LocalRoot);
	}

	const TCHAR* LexToString(EUnrealCanvasAIModelsRootSource Source)
	{
		switch (Source)
		{
		case EUnrealCanvasAIModelsRootSource::Configured:
			return TEXT("AI Models Search Paths setting");
		case EUnrealCanvasAIModelsRootSource::LocalAssets:
			return TEXT("local optional-components folder");
		case EUnrealCanvasAIModelsRootSource::None:
		default:
			return TEXT("none");
		}
	}

	FUnrealCanvasAIModelsRoot ResolveAIModelsRoot(const FString& ConfiguredPath, const FString& LocalRoot)
	{
		FUnrealCanvasAIModelsRoot Result;
		if (!ConfiguredPath.IsEmpty())
		{
			Result.Path = ConfiguredPath;
			Result.Source = EUnrealCanvasAIModelsRootSource::Configured;
			return Result;
		}

		// Even before Stage 2 has written the directory: a later download of the models
		// lands there, so the server finds them without a restart, and the server's own
		// default is a share path a machine without the share cannot reach.
		const FString LocalModelsRoot = DefaultSharedRoot(LocalRoot);
		if (!LocalModelsRoot.IsEmpty())
		{
			Result.Path = LocalModelsRoot;
			Result.Source = EUnrealCanvasAIModelsRootSource::LocalAssets;
		}
		return Result;
	}

	FString DeriveFfmpegPath(
		const FUnrealCanvasReleaseInfo& Manifest,
		const FString& LocalRoot,
		const FString& SharedRoot,
		const FString& PlatformKey)
	{
		const FUnrealCanvasAssetItem* Item = Manifest.FindAsset(FfmpegAssetId);
		if (!Item)
		{
			return FString();
		}

		const FUnrealCanvasAssetPlatform* Platform = Item->FindPlatform(PlatformKey);
		if (!Platform)
		{
			return FString();
		}

		const FString Root = ResolveAssetRoot(*Item, LocalRoot, SharedRoot);
		if (Root.IsEmpty())
		{
			return FString();
		}

		if (Item->Kind == TEXT("file"))
		{
			return FPaths::Combine(Root, Platform->Dest);
		}

		for (const FString& KeepEntry : Platform->Keep)
		{
			const FString Leaf = FPaths::GetCleanFilename(KeepEntry);
			if (Leaf == TEXT("ffmpeg.exe") || Leaf == TEXT("ffmpeg"))
			{
				return FPaths::Combine(Root, Platform->Dest, KeepEntry);
			}
		}

		// An archive that keeps no ffmpeg binary gives us nothing to point the
		// server at. Better no argument than one aimed at a directory.
		return FString();
	}
}

#undef LOCTEXT_NAMESPACE
