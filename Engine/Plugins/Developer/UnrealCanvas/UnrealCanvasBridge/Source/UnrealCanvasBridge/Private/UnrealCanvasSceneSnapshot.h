// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class ULevelSequence;
class ULevelSnapshot;
class UWorld;

/**
 * Level Snapshot capture, and the A-to-B reposition sequence built from one.
 *
 * Split out of UnrealCanvasRenderCommon when the render half became its own module. These functions are
 * about capturing and replaying WORLD STATE; the render is about turning a sequence into frames. They
 * shared a header only because they were written in the same sitting, and keeping them together would
 * have forced the render module to depend on the LevelSnapshots plugin -- which a host project may
 * not enable, and an unenabled plugin dependency is a module that fails to load rather than one that
 * degrades.
 *
 * Namespace unchanged (`UE::UnrealCanvasBridge::Render`) so every existing call site still compiles: it
 * names what this code is for, not which module it links into.
 */
namespace UE::UnrealCanvasBridge::Render
{

	// ------------------------------------------------------------------------
	// Object repositioning
	//
	// At render time we capture a whole-world Level Snapshot and serialize it to a
	// portable byte blob written under Saved/UnrealCanvasSceneState/. The render result
	// carries that file path as a "sceneStateBlobPath" annotation; the frontend
	// caches the blob as a durable artifact of the result (survives editor restart,
	// travels with the project) and hands the path back at reposition time, when the
	// tool loads the snapshot and diffs it against the edited scene to author an A→B
	// sequence (BuildRepositionSequence). FSnapshotHold (in the .cpp) keeps the live
	// snapshot rooted across the render that follows; there is no GUID registry.
	// ------------------------------------------------------------------------

	/**
	 * Capture a Level Snapshot of the editor world, serialize it to a portable byte
	 * blob, and write that blob to a transport file under Saved/UnrealCanvasSceneState/.
	 * Returns the absolute file path in OutBlobPath. The blob — not a /Game asset or
	 * registry — is the durable artifact: the Unreal Canvas frontend reads this file and
	 * stores it as a cached artifact of the render result (which survives an editor
	 * restart and travels with the project), then hands its path back at reposition
	 * time. Synchronous (SnapshotWorld + serialize). Returns false on any failure.
	 * Game-thread only.
	 */
	bool CaptureSceneSnapshotToFile(UWorld* World, FString& OutBlobPath);

	/**
	 * Read a scene-state blob file (written by CaptureSceneSnapshotToFile, then cached
	 * + re-supplied by the frontend) and deserialize it back into a transient
	 * ULevelSnapshot ready for DiffWorld / GetDeserializedActor. Returns nullptr when
	 * the file is missing/unreadable or the blob fails to deserialize. Game-thread only.
	 */
	ULevelSnapshot* LoadSceneSnapshotFromFile(const FString& BlobPath);


	/**
	 * Author a transient ULevelSequence (the A→B reposition clip) by diffing Snapshot
	 * against the live editor World:
	 *   - moved actors (in both; transform changed beyond an epsilon) get a 3D transform
	 *     track keyed at the snapshot (A) pose at t=0 and the current (B) pose at the end;
	 *   - added actors (in world, not in snapshot) get a visibility track flipped
	 *     hidden→visible at the midpoint;
	 *   - removed actors (in snapshot, not in world) are re-spawned from the snapshot as a
	 *     spawnable, present (via a spawn track) from t=0 and despawned at the midpoint.
	 * The camera animates from the SAVED render pose (CamLocation/CamRotation, t=0) to the
	 * CURRENT viewport pose (CamLocationB/CamRotationB, t=end), so the clip opens framed
	 * like the original styled frame and ends as if a fresh Viewport Render were taken from
	 * the camera's current spot — pass B==A for a frozen camera. CamFovH (saved) is held
	 * constant. TickResolution is 24000; DisplayRate is Fps; the playback range is
	 * DurationSeconds. The result lives in the transient package — the caller must keep a
	 * strong reference until the render finishes. Returns nullptr on failure.
	 */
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
		int32& OutRemovedCount);

	/**
	 * Load the scene-state blob at `BlobPath` and save it as a proper Level Snapshot asset
	 * at <PackagePath>/<AssetName> (UE's official serialization), so the user can inspect it
	 * or APPLY it to recover the captured scene state. PackagePath/AssetName come from the
	 * user's save-as dialog. Returns the saved object path, or empty on failure. Drives the
	 * canvas node's on-demand "Import Level Snapshot" action.
	 */
	FString SaveSceneSnapshotAssetFromBlob(const FString& BlobPath, const FString& PackagePath, const FString& AssetName);
}
