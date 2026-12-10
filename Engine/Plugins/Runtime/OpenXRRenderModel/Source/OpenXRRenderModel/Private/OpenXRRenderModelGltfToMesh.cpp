// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelGltfToMesh.h"

#include "Engine/StaticMesh.h"
#include "Logging/LogMacros.h"
#include "Math/Quat.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

#include "GLTFAccessor.h"
#include "GLTFAsset.h"
#include "GLTFMaterial.h"
#include "GLTFMesh.h"
#include "GLTFNode.h"
#include "GLTFReader.h"
#include "GLTFTexture.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRRenderModelGltfToMesh, Log, All);

namespace
{
	using namespace OpenXRRenderModel;

	// GLTFCore decodes glTF→UE with a Y/Z swap and leaves positions in metres. OpenXRCore's
	// ToFVector uses {-z, x, y}. The two conventions differ by a +90° yaw about UE Z;
	// (a,b,c) → (-b, a, c) reconciles them, with cm scaling folded in here.
	FORCEINLINE FVector3f ToOpenXrUe_Position(const FVector& WorldGltfCoreUe_Metres)
	{
		return FVector3f(
			float(-WorldGltfCoreUe_Metres.Y * 100.0),
			float( WorldGltfCoreUe_Metres.X * 100.0),
			float( WorldGltfCoreUe_Metres.Z * 100.0));
	}
	FORCEINLINE FVector3f ToOpenXrUe_Direction(const FVector& WorldGltfCoreUe)
	{
		return FVector3f(
			float(-WorldGltfCoreUe.Y),
			float( WorldGltfCoreUe.X),
			float( WorldGltfCoreUe.Z));
	}

	struct FAppendContext
	{
		FMeshDescription& Desc;
		FStaticMeshAttributes& Attributes;
		TVertexAttributesRef<FVector3f>         VertexPositions;
		TVertexInstanceAttributesRef<FVector3f> VINormals;
		TVertexInstanceAttributesRef<FVector3f> VITangents;
		TVertexInstanceAttributesRef<FVector2f> VIUVs;
		TPolygonGroupAttributesRef<FName>       PolyGroupMatNames;
		TArray<FGltfMaterialDesc>*              OutMaterials = nullptr;
	};

	// The image's Data pointer is owned by the FAsset/FFileReader on the call stack; memcpy out
	// before the reader is destroyed.
	bool CopyImageBytes(const GLTF::FImage& Image, TArray<uint8>& Out)
	{
		Out.Reset();
		if (!Image.Data || Image.DataByteLength == 0)
		{
			return false;
		}
		// Guard against int32 truncation in SetNumUninitialized.
		if (!ensure(Image.DataByteLength <= uint32(MAX_int32)))
		{
			return false;
		}
		Out.SetNumUninitialized(int32(Image.DataByteLength));
		FMemory::Memcpy(Out.GetData(), Image.Data, Image.DataByteLength);
		return true;
	}

	void FillMaterialDesc(const GLTF::FAsset& Asset, int32 MaterialIndex, FGltfMaterialDesc& Out)
	{
		if (!Asset.Materials.IsValidIndex(MaterialIndex))
		{
			return;
		}
		const GLTF::FMaterial& Mat = Asset.Materials[MaterialIndex];

		Out.BaseColor = FLinearColor(
			Mat.BaseColorFactor.X, Mat.BaseColorFactor.Y,
			Mat.BaseColorFactor.Z, Mat.BaseColorFactor.W);

		if (Mat.ShadingModel == GLTF::FMaterial::EShadingModel::MetallicRoughness)
		{
			Out.Metallic  = Mat.MetallicRoughness.MetallicFactor;
			Out.Roughness = Mat.MetallicRoughness.RoughnessFactor;
		}

		Out.Emissive = FLinearColor(
			Mat.EmissiveFactor.X, Mat.EmissiveFactor.Y, Mat.EmissiveFactor.Z, 1.0f);

		if (Asset.Textures.IsValidIndex(Mat.BaseColor.TextureIndex))
		{
			CopyImageBytes(Asset.Textures[Mat.BaseColor.TextureIndex].Source, Out.BaseColorTextureBytes);
		}
	}

	void AppendMeshPrimitives(
		FAppendContext& Ctx,
		const GLTF::FAsset& Asset,
		const GLTF::FMesh& Mesh,
		const FTransform& WorldTransform_GltfCoreUe,
		const FString& NodeDebugLabel)
	{
		for (int32 PrimIdx = 0; PrimIdx < Mesh.Primitives.Num(); ++PrimIdx)
		{
			const GLTF::FPrimitive& Prim = Mesh.Primitives[PrimIdx];
			if (Prim.Mode != GLTF::FPrimitive::EMode::Triangles)
			{
				continue;
			}
			if (!Prim.HasPositions())
			{
				continue;
			}

			TArray<FVector3f> PositionsLocal;
			Prim.GetPositions(PositionsLocal);
			if (PositionsLocal.IsEmpty())
			{
				continue;
			}

			TArray<FVector3f> NormalsLocal;
			if (Prim.HasNormals())
			{
				Prim.GetNormals(NormalsLocal);
			}

			TArray<FVector4f> TangentsLocal;
			if (Prim.HasTangents())
			{
				Prim.GetTangents(TangentsLocal);
			}

			TArray<FVector2f> UVsLocal;
			if (Prim.HasTexCoords(0))
			{
				Prim.GetTexCoords(0, UVsLocal);
			}

			TArray<uint32> Indices;
			Prim.GetTriangleIndices(Indices);
			if (Indices.Num() == 0 || (Indices.Num() % 3) != 0)
			{
				continue;
			}

			const FPolygonGroupID PolyGroup = Ctx.Desc.CreatePolygonGroup();
			const FName SlotName = FName(*FString::Printf(TEXT("Slot_%s_p%d"),
				*NodeDebugLabel, PrimIdx));
			Ctx.PolyGroupMatNames[PolyGroup] = SlotName;

			// Polygon-group order is preserved through BuildFromMeshDescriptions, so
			// descriptor index == final StaticMaterial slot index.
			if (Ctx.OutMaterials)
			{
				FGltfMaterialDesc Desc;
				Desc.SlotName = SlotName;
				FillMaterialDesc(Asset, Prim.MaterialIndex, Desc);
				Ctx.OutMaterials->Add(MoveTemp(Desc));
			}

			const int32 NumVerts = PositionsLocal.Num();
			TArray<FVertexID> VertexIDs;
			VertexIDs.SetNumUninitialized(NumVerts);
			Ctx.Desc.ReserveNewVertices(NumVerts);

			for (int32 v = 0; v < NumVerts; ++v)
			{
				const FVector PosLocal(
					double(PositionsLocal[v].X),
					double(PositionsLocal[v].Y),
					double(PositionsLocal[v].Z));
				const FVector PosWorld_GltfCoreUe = WorldTransform_GltfCoreUe.TransformPosition(PosLocal);
				const FVertexID Vid = Ctx.Desc.CreateVertex();
				VertexIDs[v] = Vid;
				Ctx.VertexPositions[Vid] = ToOpenXrUe_Position(PosWorld_GltfCoreUe);
			}

			const int32 NumIdx = Indices.Num();
			Ctx.Desc.ReserveNewVertexInstances(NumIdx);
			Ctx.Desc.ReserveNewTriangles(NumIdx / 3);

			for (int32 t = 0; t + 2 < NumIdx; t += 3)
			{
				const uint32 I0 = Indices[t + 0];
				const uint32 I1 = Indices[t + 1];
				const uint32 I2 = Indices[t + 2];
				if (int32(I0) >= NumVerts || int32(I1) >= NumVerts || int32(I2) >= NumVerts)
				{
					continue;
				}

				FVertexInstanceID VI[3];
				const uint32 CornerSrc[3] = { I0, I1, I2 };
				for (int32 c = 0; c < 3; ++c)
				{
					const int32 SrcIdx = int32(CornerSrc[c]);
					VI[c] = Ctx.Desc.CreateVertexInstance(VertexIDs[SrcIdx]);
					if (NormalsLocal.IsValidIndex(SrcIdx))
					{
						const FVector3f& NLocalf = NormalsLocal[SrcIdx];
						FVector NWorld = WorldTransform_GltfCoreUe.TransformVectorNoScale(
							FVector(double(NLocalf.X), double(NLocalf.Y), double(NLocalf.Z)));
						NWorld.Normalize();
						Ctx.VINormals[VI[c]] = ToOpenXrUe_Direction(NWorld);
					}
					if (TangentsLocal.IsValidIndex(SrcIdx))
					{
						const FVector4f& TLocalf = TangentsLocal[SrcIdx];
						FVector TWorld = WorldTransform_GltfCoreUe.TransformVectorNoScale(
							FVector(double(TLocalf.X), double(TLocalf.Y), double(TLocalf.Z)));
						TWorld.Normalize();
						Ctx.VITangents[VI[c]] = ToOpenXrUe_Direction(TWorld);
					}
					if (UVsLocal.IsValidIndex(SrcIdx))
					{
						Ctx.VIUVs.Set(VI[c], 0, UVsLocal[SrcIdx]);
					}
				}
				Ctx.Desc.CreateTriangle(PolyGroup, MakeArrayView(VI));
			}
		}
	}

	// Accumulates FNode::Transform top-down so sub-component meshes lay out correctly.
	void WalkNode(
		FAppendContext& Ctx,
		const GLTF::FAsset& Asset,
		int32 NodeIndex,
		const FTransform& ParentTransform_GltfCoreUe,
		const FString& AssetLabel,
		int32 Depth)
	{
		if (!Asset.Nodes.IsValidIndex(NodeIndex))
		{
			return;
		}
		const GLTF::FNode& Node = Asset.Nodes[NodeIndex];
		const FTransform World = Node.Transform * ParentTransform_GltfCoreUe;

		if (Asset.Meshes.IsValidIndex(Node.MeshIndex))
		{
			const FString Label = Node.Name.IsEmpty()
				? FString::Printf(TEXT("%s_d%d_n%d"), *AssetLabel, Depth, NodeIndex)
				: FString::Printf(TEXT("%s_%s"), *AssetLabel, *Node.Name);
			AppendMeshPrimitives(Ctx, Asset, Asset.Meshes[Node.MeshIndex], World, Label);
		}

		for (int32 ChildIndex : Node.Children)
		{
			WalkNode(Ctx, Asset, ChildIndex, World, AssetLabel, Depth + 1);
		}
	}

	void ApplyOffsetToMeshDescription(FMeshDescription& Desc, const FTransform& Offset)
	{
		if (Offset.Equals(FTransform::Identity))
		{
			return;
		}

		FStaticMeshAttributes Attributes(Desc);

		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		for (const FVertexID Vid : Desc.Vertices().GetElementIDs())
		{
			const FVector3f& P = Positions[Vid];
			const FVector Pd = Offset.TransformPosition(FVector(P.X, P.Y, P.Z));
			Positions[Vid] = FVector3f(float(Pd.X), float(Pd.Y), float(Pd.Z));
		}

		TVertexInstanceAttributesRef<FVector3f> Normals  = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		for (const FVertexInstanceID VI : Desc.VertexInstances().GetElementIDs())
		{
			{
				const FVector3f& N = Normals[VI];
				FVector Nd = Offset.TransformVectorNoScale(FVector(N.X, N.Y, N.Z));
				Nd.Normalize();
				Normals[VI] = FVector3f(float(Nd.X), float(Nd.Y), float(Nd.Z));
			}
			{
				const FVector3f& T = Tangents[VI];
				FVector Td = Offset.TransformVectorNoScale(FVector(T.X, T.Y, T.Z));
				Td.Normalize();
				Tangents[VI] = FVector3f(float(Td.X), float(Td.Y), float(Td.Z));
			}
		}
	}

	bool AppendGlbToDescriptions(
		TConstArrayView<uint8> GltfBuffer,
		const FString& DebugName,
		TArray<FMeshDescription>& OutDescriptions,
		TArray<FGltfMaterialDesc>* OutMaterials)
	{
		if (GltfBuffer.IsEmpty())
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("AppendGlbToDescriptions: empty buffer for '%s'"), *DebugName);
			return false;
		}

		GLTF::FFileReader Reader;
		GLTF::FAsset Asset;
		const bool bParsed = Reader.ReadFromBuffer(
			GltfBuffer, DebugName,
			/*bInLoadImageData=*/true,
			/*bInLoadMetadata=*/false,
			Asset);
		if (!bParsed)
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("AppendGlbToDescriptions: GLTFCore parse failed for '%s' (size=%d bytes)"),
				*DebugName, GltfBuffer.Num());
			return false;
		}
		if (Asset.Meshes.Num() == 0)
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("AppendGlbToDescriptions: asset '%s' has no meshes"), *DebugName);
			return false;
		}

		FMeshDescription& Desc = OutDescriptions.Emplace_GetRef();
		FStaticMeshAttributes Attributes(Desc);
		Attributes.Register();

		FAppendContext Ctx
		{
			Desc,
			Attributes,
			Attributes.GetVertexPositions(),
			Attributes.GetVertexInstanceNormals(),
			Attributes.GetVertexInstanceTangents(),
			Attributes.GetVertexInstanceUVs(),
			Attributes.GetPolygonGroupMaterialSlotNames(),
			OutMaterials,
		};

		// Prefer the declared scene roots; fall back to GetRootNodes for GLBs that ship no scenes.
		const FTransform Identity = FTransform::Identity;
		if (Asset.Scenes.Num() > 0 && Asset.Scenes[0].Nodes.Num() > 0)
		{
			for (int32 RootIndex : Asset.Scenes[0].Nodes)
			{
				WalkNode(Ctx, Asset, RootIndex, Identity, DebugName, 0);
			}
		}
		else
		{
			TArray<int32> Roots;
			Asset.GetRootNodes(Roots);
			if (Roots.Num() == 0)
			{
				UE_LOG(LogOpenXRRenderModelGltfToMesh, Verbose,
					TEXT("AppendGlbToDescriptions: '%s' has no scene tree; walking all nodes at identity."), *DebugName);
				for (int32 i = 0; i < Asset.Nodes.Num(); ++i)
				{
					WalkNode(Ctx, Asset, i, Identity, DebugName, 0);
				}
			}
			else
			{
				for (int32 RootIndex : Roots)
				{
					WalkNode(Ctx, Asset, RootIndex, Identity, DebugName, 0);
				}
			}
		}

		const int32 VertexCount = Desc.Vertices().Num();
		if (VertexCount == 0)
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("AppendGlbToDescriptions: '%s' produced zero vertices after scene walk"), *DebugName);
			OutDescriptions.Pop(EAllowShrinking::No);
			return false;
		}
		return true;
	}

	UStaticMesh* BuildFromDescriptions(
		TArray<FMeshDescription>& Descriptions,
		const FString& DebugName,
		TConstArrayView<FName> SlotNames)
	{
		if (Descriptions.Num() == 0)
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("BuildFromDescriptions: '%s' produced no usable mesh descriptions"), *DebugName);
			return nullptr;
		}

		TArray<const FMeshDescription*> DescriptionPtrs;
		DescriptionPtrs.Reserve(Descriptions.Num());
		for (const FMeshDescription& D : Descriptions) DescriptionPtrs.Add(&D);

		const FName MeshName = MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(),
			*FString::Printf(TEXT("OpenXR_%s"), *DebugName));
		UStaticMesh* Built = NewObject<UStaticMesh>(
			GetTransientPackage(), MeshName, RF_Transient | RF_TextExportTransient);

		// Pre-populate StaticMaterials so the build's IndexOfByPredicate-by-slot-name lookup
		// resolves; without this, every section's MaterialIndex is INDEX_NONE.
		if (SlotNames.Num() > 0)
		{
			TArray<FStaticMaterial>& SMs = Built->GetStaticMaterials();
			SMs.Reserve(SlotNames.Num());
			for (const FName& Name : SlotNames)
			{
				SMs.Emplace(nullptr, Name);
			}
		}

		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild             = true;  // required — runtime build asserts this in shipping.
		Params.bCommitMeshDescription = false;
		Params.bMarkPackageDirty      = false;
		Params.bBuildSimpleCollision  = false;

		if (!Built->BuildFromMeshDescriptions(DescriptionPtrs, Params))
		{
			UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
				TEXT("BuildFromDescriptions: BuildFromMeshDescriptions failed for '%s'"), *DebugName);
			return nullptr;
		}

		return Built;
	}
}

UStaticMesh* OpenXRRenderModel::BuildTransientStaticMesh(TConstArrayView<uint8> GltfBuffer, const FString& DebugName)
{
	TArray<FMeshDescription> Descriptions;
	if (!AppendGlbToDescriptions(GltfBuffer, DebugName, Descriptions, /*OutMaterials=*/nullptr))
	{
		return nullptr;
	}
	return BuildFromDescriptions(Descriptions, DebugName, /*SlotNames=*/{});
}

UStaticMesh* OpenXRRenderModel::BuildCompositeTransientStaticMesh(
	TConstArrayView<FGlbInput> Inputs,
	const FString& CompositeDebugName,
	TArray<FGltfMaterialDesc>& OutMaterials)
{
	if (Inputs.IsEmpty())
	{
		UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
			TEXT("BuildCompositeTransientStaticMesh: '%s' got zero inputs"), *CompositeDebugName);
		return nullptr;
	}

	TArray<FMeshDescription> Descriptions;
	int32 OkCount  = 0;
	int32 FailCount = 0;
	for (const FGlbInput& Input : Inputs)
	{
		const int32 BeforeCount = Descriptions.Num();
		if (AppendGlbToDescriptions(Input.Gltf, Input.DebugName, Descriptions, &OutMaterials))
		{
			if (Descriptions.Num() == BeforeCount + 1)
			{
				ApplyOffsetToMeshDescription(Descriptions[BeforeCount], Input.UeOffset);
			}
			++OkCount;
		}
		else
		{
			++FailCount;
		}
	}

	if (FailCount > 0)
	{
		UE_LOG(LogOpenXRRenderModelGltfToMesh, Warning,
			TEXT("BuildCompositeTransientStaticMesh '%s': %d/%d inputs failed to parse."),
			*CompositeDebugName, FailCount, Inputs.Num());
	}

	if (OkCount == 0)
	{
		return nullptr;
	}

	TArray<FName, TInlineAllocator<16>> SlotNames;
	SlotNames.Reserve(OutMaterials.Num());
	for (const FGltfMaterialDesc& M : OutMaterials)
	{
		SlotNames.Add(M.SlotName);
	}

	return BuildFromDescriptions(Descriptions, CompositeDebugName, SlotNames);
}
