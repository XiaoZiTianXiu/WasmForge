// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Declares.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector.h"
#include "Templates/UniquePtr.h"

namespace Chaos { class FDebugDrawHandle; }

/** Triangle mesh adapter for Chaos debug draw. Pimpl hides UE_INTERNAL IDebugDrawMesh derivation. */
struct FDeformableDebugDrawMesh
{
	CHAOS_API FDeformableDebugDrawMesh();
	CHAOS_API ~FDeformableDebugDrawMesh();
	FDeformableDebugDrawMesh(const FDeformableDebugDrawMesh&) = delete;
	FDeformableDebugDrawMesh& operator=(const FDeformableDebugDrawMesh&) = delete;
	FDeformableDebugDrawMesh(FDeformableDebugDrawMesh&&) noexcept;
	FDeformableDebugDrawMesh& operator=(FDeformableDebugDrawMesh&&) noexcept;

	CHAOS_API void Reserve(int32 NumTriangles);

	CHAOS_API void AddTriangle(const FVector& P0, const FVector& P1, const FVector& P2,
		const FVector& Normal, FColor C0, FColor C1, FColor C2);

	CHAOS_API int32 GetMaxTriangleIndex() const;

	CHAOS_API void DrawTo(const Chaos::FDebugDrawHandle& Handle) const;

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
