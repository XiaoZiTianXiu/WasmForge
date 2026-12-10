// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Deformable/DeformableDebugDrawMesh.h"
#include "Chaos/ChaosDebugDrawHandle.h"
#include "Chaos/ChaosDebugDrawInterface.h"
#include "Containers/Array.h"

struct FDeformableDebugDrawMesh::FImpl : public Chaos::IDebugDrawInterface::IDebugDrawMesh
{
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FIntVector3> Triangles;
	TArray<FColor> VertexColors;

	void Reserve(int32 NumTriangles)
	{
		Positions.Reserve(Positions.Num() + NumTriangles * 3);
		Normals.Reserve(Normals.Num() + NumTriangles * 3);
		Triangles.Reserve(Triangles.Num() + NumTriangles);
		VertexColors.Reserve(VertexColors.Num() + NumTriangles * 3);
	}

	void AddTriangle(const FVector& P0, const FVector& P1, const FVector& P2,
		const FVector& Normal, FColor C0, FColor C1, FColor C2)
	{
		const int32 BaseIdx = Positions.Num();
		Positions.Add(P0); Positions.Add(P1); Positions.Add(P2);
		Normals.Add(Normal); Normals.Add(Normal); Normals.Add(Normal);
		Triangles.Add(FIntVector3(BaseIdx, BaseIdx + 1, BaseIdx + 2));
		VertexColors.Add(C0); VertexColors.Add(C1); VertexColors.Add(C2);
	}

	virtual int32 GetMaxVertexIndex() const override { return Positions.Num() - 1; }
	virtual bool IsValidVertex(int32 VertexIndex) const override { return Positions.IsValidIndex(VertexIndex); }
	virtual FVector GetVertexPosition(int32 VertexIndex) const override { return Positions[VertexIndex]; }
	virtual FVector GetVertexNormal(int32 VertexIndex) const override { return Normals[VertexIndex]; }
	virtual int32 GetMaxTriangleIndex() const override { return Triangles.Num() - 1; }
	virtual bool IsValidTriangle(int32 TriangleIndex) const override { return Triangles.IsValidIndex(TriangleIndex); }
	virtual FIntVector3 GetTriangle(int32 TriangleIndex) const override { return Triangles[TriangleIndex]; }
	virtual bool HasVertexColor() const override { return VertexColors.Num() > 0; }

protected:
	virtual FColor GetVertexColorImpl(int32 VertexIndex) const override
	{
		return VertexColors.IsValidIndex(VertexIndex) ? VertexColors[VertexIndex] : FColor::White;
	}
};

FDeformableDebugDrawMesh::FDeformableDebugDrawMesh()
	: Impl(MakeUnique<FImpl>())
{
}

FDeformableDebugDrawMesh::~FDeformableDebugDrawMesh() = default;
FDeformableDebugDrawMesh::FDeformableDebugDrawMesh(FDeformableDebugDrawMesh&&) noexcept = default;
FDeformableDebugDrawMesh& FDeformableDebugDrawMesh::operator=(FDeformableDebugDrawMesh&&) noexcept = default;

void FDeformableDebugDrawMesh::Reserve(int32 NumTriangles)
{
	Impl->Reserve(NumTriangles);
}

void FDeformableDebugDrawMesh::AddTriangle(const FVector& P0, const FVector& P1, const FVector& P2,
	const FVector& Normal, FColor C0, FColor C1, FColor C2)
{
	Impl->AddTriangle(P0, P1, P2, Normal, C0, C1, C2);
}

int32 FDeformableDebugDrawMesh::GetMaxTriangleIndex() const
{
	return Impl->GetMaxTriangleIndex();
}

void FDeformableDebugDrawMesh::DrawTo(const Chaos::FDebugDrawHandle& Handle) const
{
	Handle.GetInterface().DrawMesh(*Impl);
}
