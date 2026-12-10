// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::Geometry { class FDynamicMesh3; }

/**
 * Lossless mesh copy kept for each RunMeshOps GLB (".dynmesh").
 *
 * The GLB is the portable result. The sidecar lets the next mesh op start from
 * the exact mesh instead of re-importing the GLB, so a chain of ops does not
 * lose data at every hop. Sidecars live in a store keyed by the SHA-1 of the
 * GLB's bytes, so a later call finds one from the GLB alone, however the GLB
 * reached it. A missing sidecar only means the op starts from the GLB.
 * The header records the serializer's custom versions: a sidecar from a newer
 * engine is refused and the caller falls back to the GLB. So is one whose
 * payload does not match the size and hash in its header, or that decodes to
 * an invalid mesh: it is a cache, never worth trusting over the GLB.
 * Safe to call from any thread, including two jobs filing the same GLB at once.
 */
namespace UE::UnrealCanvasBridge::MeshOps
{
	inline const TCHAR* SidecarExtension = TEXT("dynmesh");

	bool WriteMeshSidecar(const FString& Path, const UE::Geometry::FDynamicMesh3& Mesh, int32 MaterialCount, FString& OutError);

	/**
	 * Files Mesh in the store as the sidecar of the GLB at GlbPath. Written to a
	 * temp file of its own and moved in, so a reader never sees half of one.
	 * Returns the store path, or empty when it could not be filed.
	 */
	FString FileMeshSidecar(const FString& GlbPath, const UE::Geometry::FDynamicMesh3& Mesh, int32 MaterialCount);

	/** OutMaterialCount is the material slot count of the mesh the sidecar was written from. */
	bool ReadMeshSidecar(const FString& Path, UE::Geometry::FDynamicMesh3& OutMesh, int32& OutMaterialCount, FString& OutError);

	/** SHA-1 of a file's bytes, lowercase hex. Empty when the file cannot be read. */
	FString HashFile(const FString& Path);

	/** Where the sidecar for a GLB with this SHA-1 lives in the store. */
	FString SidecarPathForHash(const FString& Sha1);

	/** Deletes sidecars unused for 30 days, and temp files a day old. Reading a sidecar marks it used. */
	void PruneSidecarStore();
}
