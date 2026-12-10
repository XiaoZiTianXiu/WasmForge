// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeResult.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBlobHash.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasResultPasses.h"
#include "Misc/Paths.h"

namespace
{
	/** The version the node is currently showing.
	 *
	 *  `_activeVersionId` is written on save as a mirror of `versions[activeVersionIndex].id`, and it
	 *  is preferred here because an id survives reordering while an index does not. Measured against
	 *  the real corpus it matched in 1565/1565 nodes, disagreeing with the index exactly once -- on a
	 *  node carrying duplicate version ids, where the id is the better answer anyway. The index is the
	 *  fallback for documents written before that field existed. */
	int32 FindActiveVersionIndex(
		const TSharedPtr<FJsonObject>& NodeJson,
		const TArray<TSharedPtr<FJsonValue>>& Versions)
	{
		FString ActiveId;
		if (NodeJson->TryGetStringField(TEXT("_activeVersionId"), ActiveId) && !ActiveId.IsEmpty())
		{
			for (int32 Index = 0; Index < Versions.Num(); ++Index)
			{
				const TSharedPtr<FJsonObject>* Version = nullptr;
				FString Id;
				if (Versions[Index]->TryGetObject(Version) && Version && (*Version)->TryGetStringField(TEXT("id"), Id)
					&& Id == ActiveId)
				{
					return Index;
				}
			}
		}

		int32 ActiveIndex = INDEX_NONE;
		if (NodeJson->TryGetNumberField(TEXT("activeVersionIndex"), ActiveIndex)
			&& Versions.IsValidIndex(ActiveIndex))
		{
			return ActiveIndex;
		}

		// Neither field resolved: the newest version is what the user last produced, and showing it
		// beats showing nothing.
		return Versions.Num() - 1;
	}

	/** `data:image/webp;base64,...` -> `image/webp`. Empty when the value is not a data URL. */
	FString ExtractDataUrlMimeType(const FString& DataUrl)
	{
		static const FString Prefix = TEXT("data:");
		if (!DataUrl.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			return FString();
		}

		// Bounded scan: these payloads run to hundreds of kilobytes and the type is always in the
		// first few dozen characters.
		const int32 Limit = FMath::Min(DataUrl.Len(), 128);
		for (int32 Index = Prefix.Len(); Index < Limit; ++Index)
		{
			const TCHAR Char = DataUrl[Index];
			if (Char == TEXT(';') || Char == TEXT(','))
			{
				return DataUrl.Mid(Prefix.Len(), Index - Prefix.Len());
			}
		}

		return FString();
	}

	/** Field names of a JSON object in a stable order.
	 *
	 *  `FJsonObject::Values` is a TMap, so iterating it directly makes the answer depend on hashing --
	 *  and this decides which of an unrealRender's passes a node shows. Sorting is what makes the same
	 *  document produce the same node body twice in a row. */
	TArray<FString> GetSortedFieldNames(const TSharedPtr<FJsonObject>& Object)
	{
		TArray<FString> Names;
		Names.Reserve(Object->Values.Num());
		for (const auto& Pair : Object->Values)
		{
			// Through operator* rather than the key type: FJsonObject's key is FString in one build
			// configuration and UE::FSharedString in another, and both spell "give me the characters"
			// this way.
			Names.Emplace(*Pair.Key);
		}
		Names.Sort();
		return Names;
	}

	void AppendStringArrayField(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* FieldName,
		TArray<FString>& OutFiles)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(FieldName, Values) || !Values)
		{
			return;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString Path;
			if (Value.IsValid() && Value->TryGetString(Path) && !Path.IsEmpty())
			{
				OutFiles.AddUnique(MoveTemp(Path));
			}
		}
	}

	const TSharedPtr<FJsonObject>* GetObjectField(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
	{
		const TSharedPtr<FJsonObject>* Found = nullptr;
		return Object->TryGetObjectField(FieldName, Found) ? Found : nullptr;
	}
}

const TArray<FString>& FUnrealCanvasNodeResult::GetFileParamKeys()
{
	static const TArray<FString> Keys = {TEXT("sourcePath"), TEXT("filePath"), TEXT("path")};
	return Keys;
}

const TArray<FString>& FUnrealCanvasNodeResult::GetTextParamKeys()
{
	static const TArray<FString> Keys = {TEXT("text"), TEXT("markdown"), TEXT("prompt"), TEXT("value")};
	return Keys;
}

TArray<FUnrealCanvasVersionRef> FUnrealCanvasNodeResult::ListVersions(const TSharedPtr<FJsonObject>& NodeJson)
{
	TArray<FUnrealCanvasVersionRef> Refs;
	if (!NodeJson.IsValid())
	{
		return Refs;
	}

	const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
	if (!NodeJson->TryGetArrayField(TEXT("versions"), Versions) || !Versions || Versions->Num() == 0)
	{
		return Refs;
	}

	const int32 ActiveIndex = FindActiveVersionIndex(NodeJson, *Versions);

	Refs.Reserve(Versions->Num());
	for (int32 Index = 0; Index < Versions->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Version = nullptr;
		if (!(*Versions)[Index]->TryGetObject(Version) || !Version)
		{
			// A non-object entry is a damaged document. Kept in the list anyway, at its real index, so
			// the strip's positions still line up with `versions[]` -- silently compacting the array is
			// how a click on tile 4 ends up showing version 5.
			Refs.Add(FUnrealCanvasVersionRef{ FString(), FString(), FString(), Index, Index == ActiveIndex });
			continue;
		}

		FUnrealCanvasVersionRef Ref;
		Ref.Index = Index;
		Ref.bIsActive = (Index == ActiveIndex);
		(*Version)->TryGetStringField(TEXT("id"), Ref.Id);
		(*Version)->TryGetStringField(TEXT("type"), Ref.Type);
		if (!(*Version)->TryGetStringField(TEXT("createdAt"), Ref.CreatedAt))
		{
			(*Version)->TryGetStringField(TEXT("timestamp"), Ref.CreatedAt);
		}

		Refs.Add(MoveTemp(Ref));
	}

	return Refs;
}

FUnrealCanvasNodeResult FUnrealCanvasNodeResult::FromNodeJson(
	const TSharedPtr<FJsonObject>& NodeJson,
	int32 VersionIndex)
{
	FUnrealCanvasNodeResult Result;
	if (!NodeJson.IsValid())
	{
		return Result;
	}

	const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
	if (NodeJson->TryGetArrayField(TEXT("versions"), Versions) && Versions && Versions->Num() > 0)
	{
		Result.VersionCount = Versions->Num();

		// An out-of-range request falls back to the active version rather than to nothing: the caller
		// asking is a strip whose node has since been re-run, and showing the node's current answer
		// beats showing an empty pane.
		const int32 ShownIndex = Versions->IsValidIndex(VersionIndex)
			? VersionIndex
			: FindActiveVersionIndex(NodeJson, *Versions);

		const TSharedPtr<FJsonObject>* ActiveVersion = nullptr;
		if (Versions->IsValidIndex(ShownIndex) && (*Versions)[ShownIndex]->TryGetObject(ActiveVersion) && ActiveVersion)
		{
			Result.bHasVersion = true;
			Result.VersionIndex = ShownIndex;
			(*ActiveVersion)->TryGetStringField(TEXT("id"), Result.VersionId);

			FString Type;
			(*ActiveVersion)->TryGetStringField(TEXT("type"), Type);
			Result.bIsSnapshot = Type == TEXT("snapshot");
			if (Result.bIsSnapshot)
			{
				(*ActiveVersion)->TryGetStringField(TEXT("canvasId"), Result.ChildCanvasId);
			}

			AppendStringArrayField(*ActiveVersion, TEXT("files"), Result.Files);

			{
				// One transient copy of a large string, scoped so it is released immediately: FJsonValue
				// exposes no way to read a string field without copying it, and the preview payloads are
				// hundreds of kilobytes. Only the mime type is kept -- see the header for why.
				FString BodyPreview;
				if ((*ActiveVersion)->TryGetStringField(TEXT("bodyPreview"), BodyPreview))
				{
					Result.InlinePreviewMimeType = ExtractDataUrlMimeType(BodyPreview);
				}
			}

			// A generator that produced several named outputs records them here; for a text model that
			// map IS the result, and for an unrealRender its entries are the pass files.
			if (const TSharedPtr<FJsonObject>* Metadata = GetObjectField(*ActiveVersion, TEXT("metadata")))
			{
				if (const TSharedPtr<FJsonObject>* OutputValues = GetObjectField(*Metadata, TEXT("_outputValues")))
				{
					for (const FString& Name : GetSortedFieldNames(*OutputValues))
					{
						FString Value;
						if (!(*OutputValues)->TryGetStringField(Name, Value) || Value.IsEmpty())
						{
							continue;
						}

						if (UnrealCanvasFileTypes::KindFromPath(Value) != EUnrealCanvasMediaKind::Unknown)
						{
							Result.Files.AddUnique(Value);
						}
						else if (Result.Text.IsEmpty())
						{
							Result.Text = Value;
						}
					}
				}

				if (Result.Text.IsEmpty())
				{
					(*Metadata)->TryGetStringField(TEXT("text"), Result.Text);
				}

				// Read here, consumed by SelectPrimaryFile. It is the fallback half of the content hash
				// -- the half that answers for results in the per-version index tree, which is where
				// every mesh and splat on this machine actually sits -- and the document is the only
				// place it can be had without opening a second file per node.
				Result.MetadataContentHash = UnrealCanvasBlobHash::FromMetadata(*Metadata);
			}
		}
	}

	// Params last: a result supersedes them, but a node that has never run still has content, and for
	// the input family that is the only content it will ever have.
	if (const TSharedPtr<FJsonObject>* Params = GetObjectField(NodeJson, TEXT("params")))
	{
		if (Result.Files.Num() == 0)
		{
			for (const FString& Key : GetFileParamKeys())
			{
				FString Path;
				if ((*Params)->TryGetStringField(Key, Path) && !Path.IsEmpty())
				{
					Result.Files.Add(MoveTemp(Path));
					Result.bFilesFromParams = true;
					break;
				}
			}
		}

		if (Result.Text.IsEmpty())
		{
			for (const FString& Key : GetTextParamKeys())
			{
				const TSharedPtr<FJsonValue> Value = (*Params)->TryGetField(Key);
				FString Text;
				// TryGetString on a number or bool yields its printed form, which is exactly right for a
				// constant node: `value: 3` should read "3" in the body.
				if (Value.IsValid() && Value->Type != EJson::Null && Value->TryGetString(Text) && !Text.TrimStartAndEnd().IsEmpty())
				{
					Result.Text = MoveTemp(Text);
					Result.bTextFromParams = true;
					break;
				}
			}
		}
	}

	Result.SelectPrimaryFile();
	return Result;
}

FUnrealCanvasNodeResult FUnrealCanvasNodeResult::Resolve(
	const TSharedPtr<FJsonObject>& NodeJson,
	const FString& CanvasId,
	const FUnrealCanvasResultCache& Cache,
	int32 VersionIndex)
{
	FUnrealCanvasNodeResult Result = FromNodeJson(NodeJson, VersionIndex);

	// Document-recorded paths first: `_outputValues` survives a save and holds absolute paths from the
	// machine that ran the node, so on a shared or copied canvas they point into someone else's home
	// directory. This is the only place that knows the local roots, and doing it before the primary
	// file is chosen means a re-based path can be the primary one.
	if (Cache.IsConfigured())
	{
		bool bChanged = false;
		for (FString& File : Result.Files)
		{
			FString Resolved = Cache.ResolveRecordedPath(File);
			if (Resolved != File)
			{
				File = MoveTemp(Resolved);
				bChanged = true;
			}
		}

		if (bChanged)
		{
			Result.SelectPrimaryFile();
		}
	}

	// The document almost never carries files -- persistence strips them on every save -- so this is
	// the step that actually finds the bytes for anything that has run. It also covers a recorded path
	// that re-basing could not rescue: the cache entry is keyed by ids rather than by a path, so it
	// still resolves when the document's own answer has gone stale. Hence "does not exist" rather than
	// "is empty" -- the earlier test let a node with an unresolvable recorded path skip its own cache
	// entry and render as a failure with the bytes sitting on disk.
	const bool bPrimaryUnusable = Result.PrimaryFile.IsEmpty() || !FPaths::FileExists(Result.PrimaryFile);
	if (Result.bHasVersion && !Result.bIsSnapshot && bPrimaryUnusable && Cache.IsConfigured())
	{
		FString NodeId;
		if (NodeJson.IsValid() && NodeJson->TryGetStringField(TEXT("id"), NodeId))
		{
			TArray<FString> CachedFiles;
			if (Cache.ReadVersionFiles(CanvasId, NodeId, Result.VersionId, CachedFiles))
			{
				// The param path is a fallback taken before the cache had spoken, so once the cache has
				// spoken it is not a second deliverable -- it is the same picture under the name the
				// uploader gave it. Keeping both is how an input node with ONE pasted image grew two files
				// with different base names and, from those, a two-entry pass picker whose second entry was
				// a hash. `bFilesFromParams` is only ever set when the params fallback supplied the whole
				// list, so discarding the list wholesale is exact.
				//
				// Unconditional because getting here is already the condition: ReadVersionFiles admits only
				// paths that exist and returns false when none do, so a cache entry naming a blob that has
				// been deleted leaves this branch untaken and the upload path -- the only thing left that
				// might open -- standing.
				if (Result.bFilesFromParams)
				{
					Result.Files.Reset();
					Result.bFilesFromParams = false;
				}

				// Ahead of anything params contributed: the cache holds what the node produced, params
				// hold what it was given.
				CachedFiles.Append(MoveTemp(Result.Files));
				Result.Files = MoveTemp(CachedFiles);
				Result.SelectPrimaryFile();
			}
		}
	}

	// Last resort: a primary that still names nothing on disk is a lie the whole presentation stack
	// then tells. `HasPreviewableFile()` says yes, the viewer registry hands out an image preview, the
	// decode fails, and a node-body-sized tile does not show errors (see `UnrealCanvasImagePreviewFactory`)
	// -- so a result whose blobs never travelled with the canvas draws as an empty box that is
	// indistinguishable from one still loading. Dropping the dead paths lets it reach the reason
	// `UnrealCanvasResultPresentation` already has for it: "result not found on disk".
	//
	// One stat in the common case, and the sweep runs only on a node that is already broken. Files
	// beyond the primary are checked too, because the picker offers every one of them as a pass.
	if (!Result.PrimaryFile.IsEmpty() && !FPaths::FileExists(Result.PrimaryFile))
	{
		Result.MissingPrimaryFile = Result.PrimaryFile;
		Result.Files.RemoveAll([](const FString& File) { return !FPaths::FileExists(File); });
		Result.SelectPrimaryFile();
	}

	return Result;
}

void FUnrealCanvasNodeResult::SelectPass(const FString& PassId)
{
	if (PassId.IsEmpty())
	{
		return;
	}

	// Before the promotion below, and only once: this is the last moment `Files` is in producer order,
	// and producer order is what a picker's buttons must be in. Captured even when the id below turns
	// out to match nothing, because "which passes exist" does not depend on which one was asked for.
	if (ProducerPassIds.Num() == 0)
	{
		ProducerPassIds = UnrealCanvasResultPasses::ListPassIds(Files);
	}

	// An exact match only. `ResolvePassFile`'s fall back to the first pass is right for a VIEWER being
	// handed a stale selection, and wrong here: it would reorder `Files` to promote a file that is
	// already the primary, on every rebuild, for a pass id nothing answers to.
	const int32 Index = Files.IndexOfByPredicate([&PassId](const FString& Candidate)
	{
		return UnrealCanvasResultPasses::IsPassFile(Candidate)
			&& UnrealCanvasResultPasses::PassIdForFile(Candidate).Equals(PassId, ESearchCase::IgnoreCase);
	});

	if (Index <= 0)
	{
		return;
	}

	const FString File = Files[Index];

	// RemoveAt/Insert rather than Swap: producer order is what the rest of `Files` means, and swapping
	// would silently reorder two unrelated files to move one.
	Files.RemoveAt(Index);
	Files.Insert(File, 0);
	SelectPrimaryFile();
}

TArray<FString> FUnrealCanvasNodeResult::GetPassIds() const
{
	// `Files` is only an honest source for this while nothing has been promoted out of it, which is
	// exactly the state the capture in `SelectPass` records. Untouched results take the live path so a
	// caller never has to know whether a selection has happened.
	return ProducerPassIds.Num() > 0 ? ProducerPassIds : UnrealCanvasResultPasses::ListPassIds(Files);
}

void FUnrealCanvasNodeResult::SelectPrimaryFile()
{
	PrimaryFile.Reset();
	Kind = EUnrealCanvasMediaKind::Unknown;

	// The first file a viewer could do something with, not simply the first file: a mesh generation
	// records its `.glb` alongside a `.npy` of the same run, and index 0 is not reliably the one worth
	// showing.
	for (const FString& File : Files)
	{
		const EUnrealCanvasMediaKind FileKind = UnrealCanvasFileTypes::KindFromPath(File);
		if (FileKind != EUnrealCanvasMediaKind::Unknown)
		{
			PrimaryFile = File;
			Kind = FileKind;
			break;
		}
	}

	// Derived here rather than by whoever wants it, because it is a property of *which file* was
	// chosen and this is the one place that choice is made -- and it is re-derived on every pass, so a
	// primary that changes when the cache entry is found cannot leave a hash from the previous answer
	// behind. Empty is the normal state for anything not in the blob store and not carrying a single
	// content hash; a viewer that needs one says so rather than converting under a guessed key.
	ContentHash = UnrealCanvasBlobHash::DeriveArtifactHash(PrimaryFile, MetadataContentHash);

	if (PrimaryFile.IsEmpty() && !Text.IsEmpty())
	{
		Kind = EUnrealCanvasMediaKind::Text;
	}
}
