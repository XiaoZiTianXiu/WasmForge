// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasResultCache.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasServerClient.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FUnrealCanvasResultCache& FUnrealCanvasResultCache::Get()
{
	static FUnrealCanvasResultCache Instance;
	return Instance;
}

void FUnrealCanvasResultCache::SetRoots(TArray<FString> InRoots)
{
	Roots.Reset(InRoots.Num());

	for (FString& Root : InRoots)
	{
		if (Root.IsEmpty())
		{
			continue;
		}

		// Normalising here rather than at every use: these arrive from a JSON payload written by a
		// Rust process on Windows, so they carry backslashes, and FPaths::Combine would then build
		// mixed-separator paths that compare unequal to anything the editor produces itself.
		FPaths::NormalizeDirectoryName(Root);
		Roots.AddUnique(MoveTemp(Root));
	}

	UE_LOGF(LogUnrealCanvasClient, Log, "[UnrealCanvasClient] Result cache has %d storage root(s).", Roots.Num());
}

FString FUnrealCanvasResultCache::FindVersionDir(
	const FString& CanvasId,
	const FString& NodeId,
	const FString& VersionId) const
{
	if (CanvasId.IsEmpty() || NodeId.IsEmpty() || VersionId.IsEmpty())
	{
		return FString();
	}

	for (const FString& Root : Roots)
	{
		const FString Dir = FPaths::Combine(Root, TEXT("index"), CanvasId, NodeId, VersionId);
		if (IFileManager::Get().DirectoryExists(*Dir))
		{
			return Dir;
		}
	}

	return FString();
}

bool FUnrealCanvasResultCache::ReadVersionFiles(
	const FString& CanvasId,
	const FString& NodeId,
	const FString& VersionId,
	TArray<FString>& OutFiles) const
{
	OutFiles.Reset();

	const FString VersionDir = FindVersionDir(CanvasId, NodeId, VersionId);
	if (VersionDir.IsEmpty())
	{
		return false;
	}

	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(VersionDir, TEXT("meta.json"))))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Meta;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Meta) || !Meta.IsValid())
	{
		UE_LOGF(LogUnrealCanvasClient, Warning,
			"[UnrealCanvasClient] Cache entry for version '%ls' is not valid JSON; treating it as absent.", *VersionId);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (!Meta->TryGetArrayField(TEXT("files"), Files) || !Files)
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Files)
	{
		FString Recorded;
		if (!Value.IsValid() || !Value->TryGetString(Recorded) || Recorded.IsEmpty())
		{
			continue;
		}

		FPaths::NormalizeFilename(Recorded);

		// The recorded path is absolute and was written on this machine, so it is usually right. It
		// stops being right the moment the storage root moves or the project is opened from a
		// different mount -- and the file is always a direct child of the version directory anyway,
		// so re-basing the name recovers it. Preferring the recorded path keeps the producer's answer
		// authoritative where it still holds.
		if (FPaths::FileExists(Recorded))
		{
			OutFiles.Add(MoveTemp(Recorded));
			continue;
		}

		const FString Rebased = FPaths::Combine(VersionDir, FPaths::GetCleanFilename(Recorded));
		if (FPaths::FileExists(Rebased))
		{
			OutFiles.Add(Rebased);
		}
	}

	return OutFiles.Num() > 0;
}

FString FUnrealCanvasResultCache::FindStillImage(
	const FString& CanvasId,
	const FString& NodeId,
	const FString& VersionId,
	EUnrealCanvasStillState* OutState) const
{
	// Written here as well as in the delegate below, because the two guards in between return without
	// reaching it.
	if (OutState)
	{
		*OutState = EUnrealCanvasStillState::None;
	}

	if (VersionId.IsEmpty())
	{
		return FString();
	}

	return FindStillImageInVersionDir(FindVersionDir(CanvasId, NodeId, VersionId), OutState);
}

FString FUnrealCanvasResultCache::MakeStillImagePathForEntry(const FString& EntryKey) const
{
	TArray<FString> Parts;
	EntryKey.ParseIntoArray(Parts, TEXT("/"), /*InCullEmpty*/ true);
	if (Parts.Num() != 3)
	{
		return FString();
	}

	if (Roots.IsEmpty())
	{
		return FString();
	}

	// Mirrors the version-exact probe in FindStillImage: {root}/screenshots/{canvas}/{node}/{version}.png.
	// PNG rather than jpg because this is a capture we are making, and there is no reason to throw
	// information away on the way out of a renderer.
	return FPaths::Combine(Roots[0], TEXT("screenshots"), Parts[0], Parts[1],
		FString::Printf(TEXT("%s.png"), *Parts[2]));
}


FString FUnrealCanvasResultCache::FindStillImageForEntry(const FString& EntryKey, EUnrealCanvasStillState* OutState) const
{
	if (OutState)
	{
		*OutState = EUnrealCanvasStillState::None;
	}

	TArray<FString> Segments;
	EntryKey.ParseIntoArray(Segments, TEXT("/"), true);

	// Exactly three, not "at least three". A key with more segments is not this key, and guessing which
	// three of them to use is how a lookup starts answering confidently about the wrong version.
	if (Segments.Num() != 3)
	{
		return FString();
	}

	return FindStillImage(Segments[0], Segments[1], Segments[2], OutState);
}

FString FUnrealCanvasResultCache::FindStillImageInVersionDir(const FString& VersionDir, EUnrealCanvasStillState* OutState) const
{
	// Written once here so every early return below can stay a bare `return FString()`. "Nothing" is
	// the answer to almost every question this function is asked -- most versions record no thumbnail
	// at all -- and the interesting states overwrite it explicitly.
	if (OutState)
	{
		*OutState = EUnrealCanvasStillState::None;
	}

	if (VersionDir.IsEmpty())
	{
		return FString();
	}

	const FString MetaPath = FPaths::Combine(VersionDir, TEXT("meta.json"));
	const FDateTime MetaStamp = IFileManager::Get().GetTimeStamp(*MetaPath);
	if (MetaStamp == FDateTime::MinValue())
	{
		return FString();
	}

	// The version id, which is this directory's own name -- `index/{canvas}/{node}/{version}`. Read off
	// the path rather than passed in, so the two entry points cannot key the same result differently and
	// decode it twice.
	const FString VersionId = FPaths::GetCleanFilename(VersionDir);

	/**
	 * A SCREENSHOT the web captured, which is the only still a mesh or a splat ever has.
	 *
	 * the server records a `thumbnail` for a generation it can decode; it does not render one for a
	 * `.glb` or a `.ply`, because nothing server-side has a renderer. What does exist is the web UI's own
	 * per-version capture -- the user orbits a mesh to an angle they like and saves it -- written to
	 * `screenshots/{canvas}/{node}/{version}.png`, the same three-segment key an artifact already carries
	 * as its `CacheEntry`.
	 *
	 * Probed BEFORE meta.json is parsed and after the derived-thumb fast path, because it is a stat against
	 * a path we can compute and the alternative is reading tens of kilobytes of base64 to learn there is
	 * nothing in it. Checked for every kind, not just 3D: a version that has both is a version where the
	 * user chose an angle, and their choice is a better picture than a decoder's first frame.
	 */
	if (Roots.Num() > 0)
	{
		const FString ScreenshotStem = FPaths::Combine(
			Roots[0], TEXT("screenshots"), FPaths::GetCleanFilename(FPaths::GetPath(FPaths::GetPath(VersionDir))),
			FPaths::GetCleanFilename(FPaths::GetPath(VersionDir)), VersionId);

		static const TCHAR* ScreenshotExtensions[] = { TEXT("png"), TEXT("jpg") };
		for (const TCHAR* Extension : ScreenshotExtensions)
		{
			const FString Candidate = FString::Printf(TEXT("%s.%s"), *ScreenshotStem, Extension);
			if (FPaths::FileExists(Candidate))
			{
				if (OutState)
				{
					*OutState = EUnrealCanvasStillState::Ready;
				}
				return Candidate;
			}
		}
	}

	// Where derived data goes when there IS a storage root: beside the store it was derived from, which
	// is what the web UI and a second editor on this machine both find. A Canvas document holds absolute
	// result paths and never asks the server where results live, so it commonly has no root at all --
	// and refusing to decode in that case would be refusing the caller this function was split out for.
	// The project's own derived-data directory is the honest second choice: same lifetime rules, one
	// machine, and nothing outside this editor is looking for it.
	const FString CacheRoot = Roots.Num() > 0
		? FPaths::Combine(Roots[0], TEXT("unreal-cache"))
		: FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("UnrealCanvasResultCache"));

	// Keyed by the entry's timestamp as well as its id, because a node that re-runs writes the new
	// result into the SAME version directory: a thumb keyed by id alone would go on standing in for a
	// picture that is no longer there, and nothing would ever invalidate it.
	const FString Stem = FPaths::Combine(
		CacheRoot, TEXT("thumbs"),
		FString::Printf(TEXT("%s-%lld"), *VersionId, MetaStamp.GetTicks()));

	// Two probes and a stat each, ahead of reading the entry: this runs per cell per rebuild, and the
	// meta.json holding a thumbnail is a few tens of kilobytes of base64 that is not worth parsing to
	// re-learn something already on disk.
	static const TCHAR* Extensions[] = { TEXT("jpg"), TEXT("png") };
	for (const TCHAR* Extension : Extensions)
	{
		const FString Candidate = FString::Printf(TEXT("%s.%s"), *Stem, Extension);
		if (FPaths::FileExists(Candidate))
		{
			if (OutState)
			{
				*OutState = EUnrealCanvasStillState::Ready;
			}
			return Candidate;
		}
	}

	// A conversion asked for on an earlier call and not landed yet. Reported before the entry is even
	// read: the answer cannot change until the request completes, and re-parsing tens of kilobytes of
	// base64 once a second per tile to re-learn that is the cost this exists to avoid.
	if (Transcodes->InFlight.Contains(Stem))
	{
		if (OutState)
		{
			*OutState = EUnrealCanvasStillState::Pending;
		}
		return FString();
	}

	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *MetaPath))
	{
		return FString();
	}

	TSharedPtr<FJsonObject> Meta;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Meta) || !Meta.IsValid())
	{
		return FString();
	}

	FString DataUrl;
	if (!Meta->TryGetStringField(TEXT("thumbnail"), DataUrl) || DataUrl.IsEmpty())
	{
		/**
		 * No recorded thumbnail at all, which for a VIDEO version is the normal state rather than a gap
		 * in the store: the web draws video into a `<video>` element and gets frame zero from the
		 * browser, so the server records a thumbnail for images and none for video. A 96-pixel strip
		 * cell has no such luxury -- `UnrealCanvas.AuditVersions` counted 133 webm cells falling back to their
		 * version NUMBER, i.e. a version strip nobody can navigate by eye.
		 *
		 * So cut the frame instead of waiting for one to be recorded. Everything else -- the
		 * timestamp-keyed stem, the two-extension fast path, the in-flight ledger -- is the same
		 * machinery the webp hand-off uses, which is why this is four lines here and not a second cache.
		 */
		if (RequestVideoPoster(VersionId, Meta, Stem) && OutState)
		{
			*OutState = EUnrealCanvasStillState::Pending;
			return FString();
		}

		/**
		 * A screenshot of ANOTHER version of the same node -- last resort, and measured before being added.
		 *
		 * The version-exact probe above finds nothing on this corpus: of 60 3D versions in the cache index,
		 * **0** have a screenshot under their own version id, 9 record a meta.json thumbnail, and **29 have
		 * one under a DIFFERENT version** of the same node. So the exact-key fallback was dead code, and
		 * this is what actually covers a mesh or a splat.
		 *
		 * A stale picture, and knowingly. The alternative for those 29 is a live scene per node body, which
		 * is what exhausts the live-media pool and makes the losers draw "3D preview paused" -- a node that
		 * shows a slightly older angle of itself is a better answer than a node that explains a limit. Only
		 * reached after both version-exact sources have failed, so a node that HAS a current picture never
		 * shows an old one.
		 *
		 * The complete answer is to render our own still per version, which needs a scene mounted once and
		 * snapshotted; that is not this function's to do.
		 */
		if (Roots.Num() > 0)
		{
			const FString NodeDir = FPaths::Combine(
				Roots[0], TEXT("screenshots"),
				FPaths::GetCleanFilename(FPaths::GetPath(FPaths::GetPath(VersionDir))),
				FPaths::GetCleanFilename(FPaths::GetPath(VersionDir)));

			TArray<FString> Found;
			IFileManager::Get().FindFiles(Found, *(NodeDir / TEXT("*.png")), /*Files*/ true, /*Dirs*/ false);
			IFileManager::Get().FindFiles(Found, *(NodeDir / TEXT("*.jpg")), /*Files*/ true, /*Dirs*/ false);

			// Newest by write time, so a node screenshotted several times shows its most recent angle
			// rather than whichever the filesystem happened to list first.
			FString Newest;
			FDateTime NewestStamp = FDateTime::MinValue();
			for (const FString& Name : Found)
			{
				const FString Candidate = NodeDir / Name;
				const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Candidate);
				if (Stamp > NewestStamp)
				{
					NewestStamp = Stamp;
					Newest = Candidate;
				}
			}

			if (!Newest.IsEmpty())
			{
				if (OutState)
				{
					*OutState = EUnrealCanvasStillState::Ready;
				}
				return Newest;
			}
		}

		return FString();
	}

	// `data:image/jpeg;base64,……` -- the only shape the server writes, and anything else is a
	// remote URL or a path this has no business guessing at.
	const FString Prefix(TEXT("data:image/"));
	const FString Marker(TEXT(";base64,"));
	const int32 MarkerAt = DataUrl.Find(Marker, ESearchCase::CaseSensitive, ESearchDir::FromStart);
	if (!DataUrl.StartsWith(Prefix, ESearchCase::IgnoreCase) || MarkerAt == INDEX_NONE)
	{
		return FString();
	}

	const FString Subtype = DataUrl.Mid(Prefix.Len(), MarkerAt - Prefix.Len()).ToLower();
	FString Extension;
	if (Subtype == TEXT("jpeg") || Subtype == TEXT("jpg"))
	{
		Extension = TEXT("jpg");
	}
	else if (Subtype == TEXT("png"))
	{
		Extension = TEXT("png");
	}
	else
	{
		// webp, overwhelmingly -- the same gap as the inline canvas previews, and the majority case
		// rather than a curiosity. Writing the bytes out unchanged would only move the failure from
		// "no thumbnail" to "a file no viewer can open", so hand it to the one process on this machine
		// that already has a decoder for it and pick the result up on a later call.
		RequestTranscode(VersionId, Subtype, DataUrl, Stem);
		if (OutState)
		{
			*OutState = Transcodes->InFlight.Contains(Stem)
				? EUnrealCanvasStillState::Pending
				: EUnrealCanvasStillState::None;
		}
		return FString();
	}

	TArray<uint8> Bytes;
	if (!FBase64::Decode(DataUrl.RightChop(MarkerAt + Marker.Len()), Bytes) || Bytes.Num() == 0)
	{
		return FString();
	}

	const FString OutPath = FString::Printf(TEXT("%s.%s"), *Stem, *Extension);
	if (!FFileHelper::SaveArrayToFile(Bytes, *OutPath))
	{
		UE_LOGF(LogUnrealCanvasClient, Warning,
			"[UnrealCanvasClient] Could not write the poster frame for version '%ls' to '%ls'.",
			*VersionId, *OutPath);
		return FString();
	}

	if (OutState)
	{
		*OutState = EUnrealCanvasStillState::Ready;
	}
	return OutPath;
}

void FUnrealCanvasResultCache::RequestTranscode(
	const FString& VersionId,
	const FString& Subtype,
	const FString& DataUrl,
	const FString& Stem) const
{
	// Already asked and already answered "no". See the comment on FTranscodeLedger: without this the
	// 1Hz retry behind a refused viewer turns one unconvertible thumbnail into a permanent request
	// loop, and it is permanent precisely because nothing ever lands to stop the fast path missing.
	if (Transcodes->Refused.Contains(Stem))
	{
		return;
	}

	// Always PNG, never jpg: this path exists for formats we could not decode, and there is no reason
	// to believe such a thumbnail is opaque. The web writes WebP with alpha for cut-out subjects, and
	// a jpg would silently composite it onto black.
	const FString OutPath = Stem + TEXT(".png");

	// Marked in flight before the request is issued so a second tile asking the same question in the
	// same frame -- which is the normal case, a version is shown by a node body and its own maximized
	// view at once -- joins this one rather than starting another.
	Transcodes->InFlight.Add(Stem);

	UE_LOGF(LogUnrealCanvasClient, Verbose,
		"[UnrealCanvasClient] Version '%ls' has an image/%ls thumbnail; asking the server for a PNG.",
		*VersionId, *Subtype);

	// The data URL goes over the wire whole rather than as decoded bytes: the route takes a data URL,
	// and re-encoding here to save a third of the payload would cost a base64 round trip on the game
	// thread to move a few tens of kilobytes over loopback.
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("dataUrl"), DataUrl);

	FString Payload;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Payload);
	FJsonSerializer::Serialize(Body, Writer);

	FUnrealCanvasServerClient::Get().PostForBytes(
		TEXT("/api/image/transcode-inline"),
		Payload,
		[WeakLedger = TWeakPtr<FTranscodeLedger>(Transcodes), Stem, OutPath, VersionId](
			bool bSuccess, const TArray<uint8>& Bytes, const FText& Error)
		{
			// A weak handle rather than `this`: see FTranscodeLedger. A cache that has gone away leaves
			// nothing to record, but the file is still worth writing -- it is addressed by content, so
			// whoever asks next finds it on the fast path regardless of who asked for it.
			const TSharedPtr<FTranscodeLedger> Ledger = WeakLedger.Pin();
			if (Ledger)
			{
				Ledger->InFlight.Remove(Stem);
			}

			if (!bSuccess || Bytes.Num() == 0)
			{
				// Refused rather than retried. A failure here is a property of the bytes or of the
				// server build, not a transient one: a 415 means the server could not decode it
				// either, and an unreachable server will be unreachable for the next tile too. The
				// cost of being wrong is one missing thumbnail until the editor restarts.
				if (Ledger)
				{
					Ledger->Refused.Add(Stem);
				}
				UE_LOGF(LogUnrealCanvasClient, Warning,
					"[UnrealCanvasClient] Could not convert the poster frame for version '%ls': %ls",
					*VersionId, *Error.ToString());
				return;
			}

			if (!FFileHelper::SaveArrayToFile(Bytes, *OutPath))
			{
				if (Ledger)
				{
					Ledger->Refused.Add(Stem);
				}
				UE_LOGF(LogUnrealCanvasClient, Warning,
					"[UnrealCanvasClient] Could not write the converted poster frame for version '%ls' to '%ls'.",
					*VersionId, *OutPath);
				return;
			}

			// Nothing is notified. The two viewers that ask for a stand-in are already polling once a
			// second for a live-media slot they were refused, and that poll is what picks this up --
			// a second notification channel would be a second clock for the same fact.
			UE_LOGF(LogUnrealCanvasClient, Verbose,
				"[UnrealCanvasClient] Wrote a converted poster frame for version '%ls' to '%ls'.",
				*VersionId, *OutPath);
		});
}

bool FUnrealCanvasResultCache::RequestVideoPoster(
	const FString& VersionId,
	const TSharedPtr<FJsonObject>& Meta,
	const FString& Stem) const
{
	if (Transcodes->Refused.Contains(Stem) || Transcodes->InFlight.Contains(Stem))
	{
		// Already asked. In-flight reports Pending via the caller; refused reports None, because a video
		// ffmpeg could not open once will not open on the thousandth poll either.
		return Transcodes->InFlight.Contains(Stem);
	}

	/**
	 * The video to cut from, preferring an `.mp4` over the rest.
	 *
	 * A generated video is commonly recorded twice -- the original and a `.webm` proxy written for the
	 * browser -- and `_outputValues` points at the PROXY, because that is what a `<video>` element wants.
	 * The original is the better frame and the one a person would recognise, so this walks `files[]` in
	 * order and upgrades to an mp4 if it finds one rather than taking whichever came first. ffmpeg reads
	 * both; this is about which picture ends up in the strip.
	 */
	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (!Meta->TryGetArrayField(TEXT("files"), Files) || Files == nullptr)
	{
		return false;
	}

	FString VideoPath;
	for (const TSharedPtr<FJsonValue>& Value : *Files)
	{
		FString Candidate;
		if (!Value.IsValid() || !Value->TryGetString(Candidate) || Candidate.IsEmpty())
		{
			continue;
		}

		// Re-based, because a recorded path can name another machine's home directory -- the same reason
		// ResolveRecordedPath exists. An un-based path would make ffmpeg fail on a file that is right here.
		Candidate = ResolveRecordedPath(Candidate);
		if (UnrealCanvasFileTypes::KindFromPath(Candidate) != EUnrealCanvasMediaKind::Video)
		{
			continue;
		}

		const bool bIsMp4 = FPaths::GetExtension(Candidate, /*bIncludeDot*/ false).ToLower() == TEXT("mp4");
		if (VideoPath.IsEmpty() || bIsMp4)
		{
			VideoPath = Candidate;
			if (bIsMp4)
			{
				break;
			}
		}
	}

	if (VideoPath.IsEmpty() || !FPaths::FileExists(VideoPath))
	{
		// Not a video version, or its bytes are not on this disk. Neither is worth a request, and
		// neither is worth remembering as a refusal: a mounted layer can make the second one true later.
		return false;
	}

	const FString OutPath = Stem + TEXT(".png");

	// ffmpeg writes a file; it does not create the directory to put it in. The webp path never needed
	// this because FFileHelper makes the tree on the way past.
	const FString OutDir = FPaths::GetPath(OutPath);
	if (!IFileManager::Get().DirectoryExists(*OutDir) && !IFileManager::Get().MakeDirectory(*OutDir, /*Tree*/ true))
	{
		Transcodes->Refused.Add(Stem);
		UE_LOGF(LogUnrealCanvasClient, Warning,
			"[UnrealCanvasClient] Could not create the poster-frame directory '%ls'.", *OutDir);
		return false;
	}

	Transcodes->InFlight.Add(Stem);

	UE_LOGF(LogUnrealCanvasClient, Verbose,
		"[UnrealCanvasClient] Version '%ls' records no thumbnail; asking the server to cut a frame from '%ls'.",
		*VersionId, *VideoPath);

	/**
	 * Neither `timecode` nor `frameNumber`: the route's args end in `-frames:v 1`, so omitting both takes
	 * the first frame and omits the seek entirely. Asking for frame 0 explicitly would add a
	 * `select=eq(n,0)` filter graph for the same picture.
	 *
	 * `ffmpegPath` empty, which the server resolves to a bare `ffmpeg` on PATH. Naming a binary from here
	 * would be this process guessing at the other process's install.
	 */
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("inputPath"), VideoPath);
	Body->SetStringField(TEXT("outputPath"), OutPath);
	Body->SetStringField(TEXT("ffmpegPath"), FString());

	FString Payload;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Payload);
	FJsonSerializer::Serialize(Body, Writer);

	FUnrealCanvasServerClient::Get().PostJson(
		TEXT("/api/ffmpeg/extract-frame"),
		Payload,
		FOnUnrealCanvasResponse::CreateLambda(
			[WeakLedger = TWeakPtr<FTranscodeLedger>(Transcodes), Stem, OutPath, VersionId](
				const FUnrealCanvasResponse& Response)
		{
			const TSharedPtr<FTranscodeLedger> Ledger = WeakLedger.Pin();
			if (Ledger)
			{
				Ledger->InFlight.Remove(Stem);
			}

			/**
			 * The FILE decides, not the status code.
			 *
			 * ffmpeg can exit zero having written nothing (a stream it opened and could not decode), and
			 * an old server with no such route answers 404 while the frame may already be there from an
			 * earlier build. Probing the path is the only check that cannot disagree with what the next
			 * poll will find -- which is the whole failure shape this cache keeps running into: a success
			 * recorded by whoever asked rather than by whoever would read it.
			 */
			if (FPaths::FileExists(OutPath))
			{
				UE_LOGF(LogUnrealCanvasClient, Verbose,
					"[UnrealCanvasClient] Cut a poster frame for version '%ls' into '%ls'.", *VersionId, *OutPath);
				return;
			}

			if (Ledger)
			{
				Ledger->Refused.Add(Stem);
			}
			UE_LOGF(LogUnrealCanvasClient, Warning,
				"[UnrealCanvasClient] Could not cut a poster frame for version '%ls': %ls",
				*VersionId, *Response.ErrorText.ToString());
		}));

	return true;
}

FString FUnrealCanvasResultCache::ResolveRecordedPath(const FString& RecordedPath) const
{
	if (RecordedPath.IsEmpty())
	{
		return RecordedPath;
	}

	FString Normalized = RecordedPath;
	FPaths::NormalizeFilename(Normalized);

	if (FPaths::FileExists(Normalized))
	{
		return Normalized;
	}

	// Directories the server creates directly under a storage root. The first one the path contains
	// is the split point: the root is a prefix, so an earlier match cannot be a coincidence from a
	// deeper directory, and taking the earliest keeps the longest tail.
	static const TCHAR* StorageSubdirs[] = {
		TEXT("/blobs/"), TEXT("/index/"), TEXT("/uploads/"), TEXT("/screenshots/"),
		TEXT("/unreal-cache/"), TEXT("/canvases/"), TEXT("/canvas-meta/"),
	};

	int32 TailStart = INDEX_NONE;
	for (const TCHAR* Subdir : StorageSubdirs)
	{
		const int32 Found = Normalized.Find(Subdir, ESearchCase::IgnoreCase, ESearchDir::FromStart);
		if (Found != INDEX_NONE && (TailStart == INDEX_NONE || Found < TailStart))
		{
			TailStart = Found;
		}
	}

	if (TailStart == INDEX_NONE)
	{
		return Normalized;
	}

	// +1 to drop the leading separator, so Combine does not build a root-relative path.
	const FString Tail = Normalized.RightChop(TailStart + 1);

	for (const FString& Root : Roots)
	{
		const FString Candidate = FPaths::Combine(Root, Tail);
		if (FPaths::FileExists(Candidate))
		{
			UE_LOGF(LogUnrealCanvasClient, Verbose,
				"[UnrealCanvasClient] Re-based a recorded result path onto this machine: '%ls' -> '%ls'.",
				*Normalized, *Candidate);
			return Candidate;
		}
	}

	return Normalized;
}

const TArray<int32>& FUnrealCanvasResultCache::GetMipTiers()
{
	// Mirrors MIP_TIERS in the server's services/image_mips.rs. Paired constant: if the server
	// grows a tier, this list only costs a missed optimisation, never a wrong file.
	static const TArray<int32> Tiers = {512, 1024, 2048};
	return Tiers;
}

FString FUnrealCanvasResultCache::FindDisplayFile(const FString& SourcePath, int32 DesiredMaxDim)
{
	if (SourcePath.IsEmpty() || DesiredMaxDim <= 0)
	{
		return SourcePath;
	}

	const FString Directory = FPaths::GetPath(SourcePath);
	const FString Stem = FPaths::GetBaseFilename(SourcePath);
	if (Directory.IsEmpty() || Stem.IsEmpty())
	{
		return SourcePath;
	}

	for (const int32 Tier : GetMipTiers())
	{
		if (Tier < DesiredMaxDim)
		{
			// Smaller than asked for: using it would show a visibly soft tile. Keep climbing.
			continue;
		}

		// The server picks the variant's format from the source's alpha capability, so both spellings
		// have to be probed -- guessing costs a wrong miss and a full-size decode.
		for (const TCHAR* Extension : {TEXT("png"), TEXT("jpg")})
		{
			const FString Candidate = FPaths::Combine(
				Directory, FString::Printf(TEXT("%s-%d.%s.%s"), *Stem, Tier, UE::UnrealCanvas::ExternalNames::MipVariantTag, Extension));

			if (FPaths::FileExists(Candidate))
			{
				return Candidate;
			}
		}
	}

	return SourcePath;
}
