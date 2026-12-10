// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSceneSnapshot.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Bindings/MovieSceneReplaceableBinding.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CineCameraComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/Ticker.h"
#include "Data/LevelSnapshot.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Evaluation/Blending/MovieSceneBlendType.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "LevelSequence.h"
#include "LevelSnapshotsFunctionLibrary.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasRenderCommon.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "MovieScene.h"
#include "MovieSceneCommonHelpers.h"
#include "SequencerUtilities.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneSpawnSection.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "MovieSceneObjectBindingID.h"
#include "Tracks/MovieSceneVisibilityTrack.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"

/**
 * Level Snapshot capture and the A-to-B reposition sequence built from one.
 *
 * Came back here when the render half moved out to the UnrealCanvasRender module. It travelled with the
 * render originally only because it shared a file, and taking it along would have made a module whose
 * job is "produce frames" depend on the LevelSnapshots plugin to hold a pointer the render never
 * dereferences -- and a plugin dependency is not free: a host project that does not enable
 * LevelSnapshots gets a module that fails to LOAD, which is how this was found.
 *
 * Still `UE::UnrealCanvasBridge::Render`, so every call site is unchanged. The namespace is about what this
 * code is for, not which module it links into.
 */
namespace UE::UnrealCanvasBridge::Render
{

namespace
{
	// Serialize a ULevelSnapshot's persistent state to a self-contained byte blob.
	// FObjectAndNameAsStringProxyArchive stores name/object references as strings so
	// they resolve after a fresh load (the level is the same — Perforce-synced). The
	// transient snapshot world + caches are UPROPERTY(Transient) and bIsPersistent
	// skips them; they're rebuilt lazily on the first DiffWorld/GetDeserializedActor
	// after load. Tagged property serialization makes the blob self-describing within
	// the same engine build (capture + restore always run the same build).
	bool SerializeSnapshotToBlob(ULevelSnapshot* Snapshot, TArray<uint8>& OutBytes)
	{
		if (!Snapshot)
		{
			return false;
		}
		FMemoryWriter MemWriter(OutBytes, /*bIsPersistent=*/true);
		FObjectAndNameAsStringProxyArchive Ar(MemWriter, /*bLoadIfFindFails=*/false);
		Snapshot->Serialize(Ar);
		return OutBytes.Num() > 0 && !MemWriter.IsError();
	}

	ULevelSnapshot* DeserializeSnapshotFromBlob(const TArray<uint8>& Bytes)
	{
		if (Bytes.Num() == 0)
		{
			return nullptr;
		}
		ULevelSnapshot* Snapshot = NewObject<ULevelSnapshot>(GetTransientPackage());
		if (!Snapshot)
		{
			return nullptr;
		}
		FMemoryReader MemReader(Bytes, /*bIsPersistent=*/true);
		FObjectAndNameAsStringProxyArchive Ar(MemReader, /*bLoadIfFindFails=*/true);
		Snapshot->Serialize(Ar);
		return MemReader.IsError() ? nullptr : Snapshot;
	}
}

// ---------------------------------------------------------------------------
// Object repositioning: snapshot capture/registry/diff + sequence authoring
// ---------------------------------------------------------------------------

namespace
{
	// The relative (local) transform a 3D Transform track keys, read straight off the
	// root component (GetRelativeTransform) — reliable even on a freshly-deserialized
	// snapshot actor whose ComponentToWorld isn't registered yet (unlike
	// GetActorTransform, which can read stale/identity there). For an unparented actor
	// this equals the world transform; for a PARENTED actor it is relative-to-parent,
	// which only renders correctly when that parent is unchanged (or itself driven by a
	// track here). This feature targets unparented props, so the common case is exact.
	FTransform RelativeTransformOf(const AActor* Actor)
	{
		if (const USceneComponent* Root = Actor ? Actor->GetRootComponent() : nullptr)
		{
			return Root->GetRelativeTransform();
		}
		return Actor ? Actor->GetActorTransform() : FTransform::Identity;
	}

	/**
	 * Process-lifetime GC hold for captured/loaded snapshots. CRITICAL for World Partition levels:
	 * TakeLevelSnapshot, or a deserialized snapshot, creates a transient WP world. If GC collects the
	 * snapshot DURING the MRG/PIE render that immediately follows, that world's WorldPartitionSubsystem
	 * is torn down mid-render ("destroyed while still initialized") and crashes the editor. Holding a
	 * strong ref keeps the snapshot and its world alive across that render; eviction (oldest-first) only
	 * ever destroys old worlds between renders, at a safe idle point. Bounded so retained WP worlds do
	 * not grow without limit.
	 */
	struct FSnapshotHold
	{
		static constexpr int32 MaxEntries = 6;
		TArray<TStrongObjectPtr<ULevelSnapshot>> Snapshots;
	};
	FSnapshotHold& SnapshotHoldReg()
	{
		static FSnapshotHold* Hold = new FSnapshotHold();
		return *Hold;
	}
	void HoldSnapshotAlive(ULevelSnapshot* Snapshot)
	{
		if (!Snapshot)
		{
			return;
		}
		FSnapshotHold& H = SnapshotHoldReg();
		H.Snapshots.Emplace(Snapshot);
		while (H.Snapshots.Num() > FSnapshotHold::MaxEntries)
		{
			H.Snapshots.RemoveAt(0);
		}
	}

	// Save the captured snapshot as a proper /Game asset so it can be opened in the
	// Level Snapshots editor to verify what was captured — and, critically, this uses
	// UE's OFFICIAL package serialization (the duplicate deep-copies SerializedData),
	// unlike the hand-rolled memory-archive blob. Returns the asset's object path
	// (/Game/...X.X) on success, empty on failure.
	// Saves `Snapshot` to <PackagePath>/<AssetName>. PackagePath is a long package path
	// (folder, e.g. "<GeneratedContentRoot>/SceneState"); AssetName is the asset's name. Both come
	// from the user's save-as dialog (or a default). Returns the object path on success.
	FString SaveSnapshotAsset(ULevelSnapshot* Snapshot, const FString& PackagePath, const FString& AssetName)
	{
		if (!Snapshot || AssetName.IsEmpty() || PackagePath.IsEmpty())
		{
			return FString();
		}
		const FString PackageName = FString::Printf(TEXT("%s/%s"), *PackagePath, *AssetName);
		// Validate before CreatePackage/SavePackage — the SaveSceneSnapshot MCP tool is
		// reachable over localhost and its SkipDialog automation path can supply an
		// arbitrary DestinationPath/AssetName. A bad name would otherwise reach SavePackage
		// with an empty filename. (The save-as dialog path always yields a valid name.)
		FText InvalidReason;
		if (!FPackageName::IsValidLongPackageName(PackageName, /*bIncludeReadOnlyRoots=*/false, &InvalidReason))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] SaveSnapshotAsset: '%ls' is not a valid package name: %ls",
				*PackageName, *InvalidReason.ToString());
			return FString();
		}
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			return FString();
		}
		Package->FullyLoad();
		ULevelSnapshot* AssetSnapshot = DuplicateObject<ULevelSnapshot>(Snapshot, Package, FName(*AssetName));
		if (!AssetSnapshot)
		{
			return FString();
		}
		AssetSnapshot->SetFlags(RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(AssetSnapshot);
		Package->MarkPackageDirty();

		const FString FileName = FPackageName::LongPackageNameToFilename(
			PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, AssetSnapshot, *FileName, SaveArgs);

		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Saved scene-state snapshot asset %ls (saved=%d, file=%ls)",
			*ObjectPath, bSaved ? 1 : 0, *FileName);
		return bSaved ? ObjectPath : FString();
	}
}

bool CaptureSceneSnapshotToFile(UWorld* World, FString& OutBlobPath)
{
	OutBlobPath.Reset();
	if (!World)
	{
		return false;
	}

	const FName SnapshotName(*FString::Printf(
		TEXT("UnrealCanvasSceneSnapshot_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));

	// InPackage = nullptr → the snapshot is created in the transient package (never an
	// asset); SnapshotWorld runs synchronously inside TakeLevelSnapshot_Internal.
	ULevelSnapshot* Snapshot = ULevelSnapshotsFunctionLibrary::TakeLevelSnapshot_Internal(
		World, SnapshotName, /*InPackage=*/nullptr, TEXT("Unreal Canvas object-reposition scene capture"));
	if (!Snapshot)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] Failed to capture Level Snapshot for object repositioning.");
		return false;
	}
	// Keep it (and its transient WP world) alive across the render that follows, so GC
	// can't tear the WorldPartitionSubsystem down mid-render and crash. See FSnapshotHold.
	HoldSnapshotAlive(Snapshot);

	// We do NOT save a /Game snapshot asset here — the portable blob below is the durable
	// artifact the reposition loads. Saving the snapshot to the content browser (to inspect
	// or to recover/apply the captured scene state) is on demand, via the canvas node's
	// "Import Level Snapshot" action → SaveSceneSnapshotAssetFromBlob.

	TArray<uint8> Bytes;
	if (!SerializeSnapshotToBlob(Snapshot, Bytes))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to serialize the Level Snapshot blob.");
		return false;
	}

	// Write the blob to a transport file under Saved/. This is NOT the durable copy —
	// the Unreal Canvas frontend reads it and stores it as a cached artifact of the render
	// result (which travels with the project), then hands its path back at reposition
	// time. So a /Game asset / Perforce checkout is never involved.
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasSceneState"));
	IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true);
	const FString FilePath = FPaths::Combine(
		Dir, FString::Printf(TEXT("scene_%s.lsnap"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	if (!FFileHelper::SaveArrayToFile(Bytes, *FilePath))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to write scene-state blob to %ls", *FilePath);
		return false;
	}
	OutBlobPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*FilePath);
	UE_LOGF(LogUnrealCanvasBridge, Log,
		"[UnrealCanvasBridge] Captured scene-state blob (%d bytes) → %ls", Bytes.Num(), *OutBlobPath);
	return true;
}

ULevelSnapshot* LoadSceneSnapshotFromFile(const FString& BlobPath)
{
	if (BlobPath.IsEmpty())
	{
		return nullptr;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *BlobPath))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Could not read scene-state blob: %ls", *BlobPath);
		return nullptr;
	}
	ULevelSnapshot* Snapshot = DeserializeSnapshotFromBlob(Bytes);
	if (!Snapshot)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to deserialize scene-state blob: %ls", *BlobPath);
		return nullptr;
	}
	// Hold it alive across the reposition render too (DiffWorld lazily builds the same
	// kind of transient WP world). See FSnapshotHold.
	HoldSnapshotAlive(Snapshot);
	return Snapshot;
}


static void AddTransformTrackAB(
	UMovieScene* MovieScene, const FGuid& Guid, const TRange<FFrameNumber>& Range,
	FFrameNumber StartTick, FFrameNumber EndTick, const FTransform& A, const FTransform& B)
{
	if (!MovieScene || !Guid.IsValid()) { return; }
	UMovieScene3DTransformTrack* Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid);
	if (!Track) { return; }
	UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(Track->CreateNewSection());
	if (!Section) { return; }
	Section->SetRange(Range);
	Section->SetBlendType(EMovieSceneBlendType::Absolute);
	Track->UMovieSceneTrack::AddSection(*Section);

	TArrayView<FMovieSceneDoubleChannel*> Channels =
		Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	if (Channels.Num() < 9) { return; }

	const FVector  AL = A.GetLocation(), BL = B.GetLocation();
	const FRotator AR = A.Rotator(),     BR = B.Rotator();
	const FVector  AS = A.GetScale3D(),  BS = B.GetScale3D();
	auto KeyAB = [StartTick, EndTick](FMovieSceneDoubleChannel* Ch, double AVal, double BVal)
	{
		Ch->AddLinearKey(StartTick, AVal);
		Ch->AddLinearKey(EndTick,   BVal);
	};
	// Shortest-path target for an angle channel: A + the wrapped delta.
	auto ShortAngle = [](double From, double To) { return From + FMath::UnwindDegrees(To - From); };
	KeyAB(Channels[0], AL.X, BL.X);
	KeyAB(Channels[1], AL.Y, BL.Y);
	KeyAB(Channels[2], AL.Z, BL.Z);
	KeyAB(Channels[3], AR.Roll,  ShortAngle(AR.Roll,  BR.Roll));
	KeyAB(Channels[4], AR.Pitch, ShortAngle(AR.Pitch, BR.Pitch));
	KeyAB(Channels[5], AR.Yaw,   ShortAngle(AR.Yaw,   BR.Yaw));
	KeyAB(Channels[6], AS.X, BS.X);
	KeyAB(Channels[7], AS.Y, BS.Y);
	KeyAB(Channels[8], AS.Z, BS.Z);
}

ULevelSequence* BuildRepositionSequence(
	ULevelSnapshot* Snapshot,
	UWorld* World,
	double DurationSeconds,
	int32 Fps,
	const FVector& CamLocation,
	const FRotator& CamRotation,
	float CamFovH,
	const FVector& CamLocationB,
	const FRotator& CamRotationB,
	int32& OutMovedCount,
	int32& OutAddedCount,
	int32& OutRemovedCount)
{
	OutMovedCount = OutAddedCount = OutRemovedCount = 0;
	if (!Snapshot || !World)
	{
		return nullptr;
	}
	if (DurationSeconds <= 0.0) { DurationSeconds = 4.0; }
	if (Fps <= 0) { Fps = 24; }

	// -- Diff the captured snapshot against the live (edited) world --
	struct FMovedActor { AActor* Actor; FTransform ATransform; };
	TArray<FMovedActor> Moved;
	TArray<AActor*> Added;
	TArray<FSoftObjectPath> Removed;
	int32 MatchedCount = 0;
	int32 DeserializeFails = 0;
	double MaxLocDelta = 0.0;   // largest A→B translation across matched actors (cm); diagnoses detection

	Snapshot->DiffWorld(World,
		ULevelSnapshot::FActorConsumer::CreateLambda([Snapshot, &Moved, &MatchedCount, &DeserializeFails, &MaxLocDelta](AActor* WorldActor)
		{
			if (!WorldActor) { return; }
			++MatchedCount;
			// Compare the snapshot (A) vs current (B) transform directly. NO fast
			// HasChangedSinceSnapshotWasTaken pre-filter: on World Partition actors its
			// hash can miss a transform-only move and silently drop every repositioned
			// object. The compare below is the reliable signal.
			TOptional<TNonNullPtr<AActor>> SnapActor = Snapshot->GetDeserializedActor(FSoftObjectPath(WorldActor));
			if (!SnapActor.IsSet())
			{
				++DeserializeFails;
				return;
			}
			const FTransform A = RelativeTransformOf(SnapActor.GetValue());
			const FTransform B = RelativeTransformOf(WorldActor);
			MaxLocDelta = FMath::Max(MaxLocDelta, FVector::Distance(A.GetLocation(), B.GetLocation()));
			// Only actors that actually moved (translation/rotation/scale beyond an
			// epsilon) get a track — everything else stays put for free.
			if (!A.Equals(B, 0.1))
			{
				Moved.Add({ WorldActor, A });
			}
		}),
		ULevelSnapshot::FActorPathConsumer::CreateLambda([&Removed](const FSoftObjectPath& RemovedPath)
		{
			Removed.Add(RemovedPath);
		}),
		ULevelSnapshot::FActorConsumer::CreateLambda([&Added](AActor* WorldActor)
		{
			if (WorldActor) { Added.Add(WorldActor); }
		}));

	// Always log the breakdown — the single most useful line for diagnosing a
	// "nothing detected" reposition (matched=0 → diff didn't match actors;
	// deserializeFails>0 → blob didn't round-trip; maxLocDelta~0 → snapshot == current).
	UE_LOGF(LogUnrealCanvasBridge, Log,
		"[UnrealCanvasBridge] Reposition diff: matched=%d (deserializeFails=%d), moved=%d, added=%d, removed=%d, maxLocDelta=%.2fcm",
		MatchedCount, DeserializeFails, Moved.Num(), Added.Num(), Removed.Num(), MaxLocDelta);

	// A camera-only reposition is valid: re-frame the SAME scene from a new angle
	// (all object identities preserved) by animating the camera saved→current with no
	// object tracks. So only bail when objects AND the camera are unchanged.
	const bool bCameraMoved =
		!CamLocation.Equals(CamLocationB, 0.5) || !CamRotation.Equals(CamRotationB, 0.5);
	if (Moved.Num() == 0 && Added.Num() == 0 && Removed.Num() == 0 && !bCameraMoved)
	{
		// Truly nothing changed (no object edits, camera at the saved pose) — let the
		// caller decide how to report it.
		return nullptr;
	}
	if (Moved.Num() == 0 && Added.Num() == 0 && Removed.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Reposition: camera-only (objects unchanged) — re-framing the scene from the new viewport pose.");
	}

	// -- Create the transient sequence + movie scene from scratch --
	ULevelSequence* Seq = NewObject<ULevelSequence>(
		GetTransientPackage(), ULevelSequence::StaticClass(), NAME_None, RF_Transient);
	if (!Seq)
	{
		return nullptr;
	}
	Seq->Initialize();
	UMovieScene* MovieScene = Seq->GetMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	const FFrameRate TickResolution(24000, 1);
	const FFrameRate DisplayRate(Fps, 1);
	MovieScene->SetTickResolutionDirectly(TickResolution);
	MovieScene->SetDisplayRate(DisplayRate);

	const FFrameNumber StartTick(0);
	const FFrameNumber EndTick = TickResolution.AsFrameNumber(DurationSeconds);
	const FFrameNumber MidTick(EndTick.Value / 2);
	const TRange<FFrameNumber> FullRange(StartTick, EndTick);
	MovieScene->SetPlaybackRange(FullRange);

	// -- Moved actors: a 3D transform track keyed A (t=0) → B (t=end) --
	for (const FMovedActor& M : Moved)
	{
		const FGuid Guid = MovieScene->AddPossessable(M.Actor->GetActorLabel(), M.Actor->GetClass());
		if (!Guid.IsValid()) { continue; }
		Seq->BindPossessableObject(Guid, *M.Actor, World);
		AddTransformTrackAB(MovieScene, Guid, FullRange, StartTick, EndTick,
			M.ATransform, RelativeTransformOf(M.Actor));
		++OutMovedCount;
	}

	// -- Added actors: a visibility track flipped hidden→visible at the midpoint --
	for (AActor* AddedActor : Added)
	{
		const FGuid Guid = MovieScene->AddPossessable(AddedActor->GetActorLabel(), AddedActor->GetClass());
		if (!Guid.IsValid()) { continue; }
		Seq->BindPossessableObject(Guid, *AddedActor, World);

		UMovieSceneVisibilityTrack* VisTrack = MovieScene->AddTrack<UMovieSceneVisibilityTrack>(Guid);
		if (!VisTrack) { continue; }
		UMovieSceneBoolSection* Section = Cast<UMovieSceneBoolSection>(VisTrack->CreateNewSection());
		if (!Section) { continue; }
		Section->SetRange(FullRange);
		VisTrack->UMovieSceneTrack::AddSection(*Section);

		// The visibility section's bool channel stores "visible" semantics (runtime-verified:
		// false=hidden, true=visible). Added objects: hidden at t=0, visible from the midpoint,
		// so the last frame (the deliverable) shows them present.
		const TArray<FFrameNumber> Times = { StartTick, MidTick };
		const TArray<bool>         Values = { false, true };
		Section->GetChannel().AddKeys(Times, Values);

		++OutAddedCount;
	}

	// -- Removed actors: re-spawn from the snapshot, visible at t=0, hidden from the
	// midpoint. GetDeserializedActor returns the snapshot's reconstructed actor — full
	// definition (mesh/materials/components) at its original (A) transform. We spawn a
	// real copy of it in the render world and bind THAT as the spawnable template (then
	// destroy the copy) — exactly the camera path below, which instantiates reliably.
	// Passing the snapshot-world actor straight to CreateOrReplaceBinding did NOT
	// reliably spawn (the template lives in the snapshot's transient world). The last
	// frame (the deliverable) omits it, matching "this object is gone now". Logged
	// per-actor so a removed object that never appears is diagnosable from the log. --
	for (const FSoftObjectPath& RemovedPath : Removed)
	{
		TOptional<TNonNullPtr<AActor>> SnapActorOpt = Snapshot->GetDeserializedActor(RemovedPath);
		if (!SnapActorOpt.IsSet())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Reposition: removed actor '%ls' could NOT be deserialized from the snapshot — it won't appear in the clip. (The snapshot blob may not round-trip enough to reconstruct a removed actor.)",
				*RemovedPath.ToString());
			continue;
		}
		AActor* Template = SnapActorOpt.GetValue();

		// The snapshot (A) pose. Use RelativeTransformOf (root GetRelativeTransform),
		// NOT GetActorTransform: the deserialized snapshot actor's components aren't
		// fully registered, so its component-to-world transform reads stale/identity
		// (the bug that placed the re-spawned box in a far-away location). This is the
		// same accessor the moved-actor path uses, which places correctly.
		const FTransform SnapXf = RelativeTransformOf(Template);

		// Spawn a real world copy from the snapshot actor (Template provides the
		// property values; the actor is created in `World`), at the snapshot (A) pose.
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.Template = Template;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* WorldCopy = World->SpawnActor<AActor>(Template->GetClass(), SnapXf, SpawnParams);
		if (!WorldCopy)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Reposition: failed to spawn a world copy of removed actor '%ls' (class %ls) — skipping.",
				*RemovedPath.ToString(), *Template->GetClass()->GetName());
			continue;
		}

		UE::Sequencer::FCreateBindingParams BindingParams;
		BindingParams.bSpawnable = true;
		BindingParams.BindingNameOverride = Template->GetActorLabel();
		const FGuid Guid = FSequencerUtilities::CreateOrReplaceBinding(nullptr, Seq, WorldCopy, BindingParams);
		WorldCopy->Destroy();
		if (!Guid.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Reposition: spawnable binding failed for removed actor '%ls' — skipping.",
				*RemovedPath.ToString());
			continue;
		}

		// A SPAWN track is what actually makes Sequencer instantiate the spawnable — a
		// visibility track alone does not (a bound-but-unspawned actor never appears;
		// that's why the camera, forced to spawn by its camera-cut, worked but this
		// didn't). Spawned over [0, mid] = the actor exists (and renders) for the first
		// half, then despawns — matching "this object is gone now" by the deliverable
		// last frame. Get-or-create so we don't double-add if the binding API made one.
		UMovieSceneSpawnTrack* SpawnTrack = Cast<UMovieSceneSpawnTrack>(
			MovieScene->FindTrack(UMovieSceneSpawnTrack::StaticClass(), Guid));
		if (!SpawnTrack) { SpawnTrack = MovieScene->AddTrack<UMovieSceneSpawnTrack>(Guid); }
		if (!SpawnTrack)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Reposition: could not add a spawn track for removed actor '%ls' — it won't appear.",
				*RemovedPath.ToString());
			continue;
		}
		SpawnTrack->SetObjectId(Guid);
		SpawnTrack->RemoveAllAnimationData();
		UMovieSceneSpawnSection* SpawnSection = Cast<UMovieSceneSpawnSection>(SpawnTrack->CreateNewSection());
		if (!SpawnSection)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Reposition: could not create a spawn section for removed actor '%ls'.",
				*RemovedPath.ToString());
			continue;
		}
		SpawnSection->SetRange(TRange<FFrameNumber>(StartTick, MidTick));
		SpawnSection->GetChannel().SetDefault(true); // spawned (true) over the section range
		SpawnTrack->UMovieSceneTrack::AddSection(*SpawnSection);

		// Pin the spawnable at the snapshot (A) pose with a static transform track — the
		// authoritative placement (a spawnable's default spawn transform is unreliable
		// here for the same component-registration reason). A→A = no motion.
		AddTransformTrackAB(MovieScene, Guid, FullRange, StartTick, EndTick, SnapXf, SnapXf);

		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Reposition: removed actor '%ls' re-spawned (present 0→mid, then despawned).",
			*RemovedPath.ToString());
		++OutRemovedCount;
	}

	// -- Camera: a spawnable that animates from the SAVED render pose (A, t=0) to the
	// CURRENT editor-viewport pose (B, t=end). So the clip opens framed like the
	// original styled frame (@image1) and ends as if a fresh Viewport Render were taken
	// from where the camera is now — letting the user re-aim the camera too, alongside
	// moving objects. When B==A (caller passed no new pose) it's a frozen camera, as
	// before. FOV is held at the saved (A) value — re-aim animates position/rotation;
	// a FOV change between A and B is not interpolated (rare for a position tweak).
	// Mirrors BuildViewportCameraOverrideSequence's free-perspective spawnable branch.
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ACameraActor* Template = World->SpawnActor<ACameraActor>(SpawnParams))
		{
			Template->SetActorLabel(TEXT("UnrealCanvasRepositionCamera"));
			Template->SetActorLocation(CamLocation);
			Template->SetActorRotation(CamRotation);
			if (UCameraComponent* Comp = Template->GetCameraComponent())
			{
				Comp->SetFieldOfView(CamFovH > 0.f ? CamFovH : 90.f);
			}

			UE::Sequencer::FCreateBindingParams BindingParams;
			BindingParams.bSpawnable = true;
			BindingParams.BindingNameOverride = Template->GetActorLabel();
			const FGuid CameraBinding = FSequencerUtilities::CreateOrReplaceBinding(nullptr, Seq, Template, BindingParams);
			Template->Destroy();

			if (CameraBinding.IsValid())
			{
				// Animate the camera pose A (saved) → B (current viewport).
				AddTransformTrackAB(MovieScene, CameraBinding, FullRange, StartTick, EndTick,
					FTransform(CamRotation, CamLocation), FTransform(CamRotationB, CamLocationB));

				if (UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(
						MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass())))
				{
					if (UMovieSceneCameraCutSection* CutSection =
							CutTrack->AddNewCameraCut(UE::MovieScene::FRelativeObjectBindingID(CameraBinding), StartTick))
					{
						CutSection->SetRange(FullRange);
					}
				}
			}
		}
	}

	return Seq;
}

FString SaveSceneSnapshotAssetFromBlob(const FString& BlobPath, const FString& PackagePath, const FString& AssetName)
{
	ULevelSnapshot* Snapshot = LoadSceneSnapshotFromFile(BlobPath);
	if (!Snapshot)
	{
		return FString();
	}
	// SaveSnapshotAsset duplicates the snapshot into the chosen package via UE's official
	// serialization and SavePackages it — synchronous, so the loaded snapshot stays valid
	// throughout. Returns the saved object path (<PackagePath>/<AssetName>.<AssetName>).
	return SaveSnapshotAsset(Snapshot, PackagePath, AssetName);
}


} // namespace UE::UnrealCanvasBridge::Render
