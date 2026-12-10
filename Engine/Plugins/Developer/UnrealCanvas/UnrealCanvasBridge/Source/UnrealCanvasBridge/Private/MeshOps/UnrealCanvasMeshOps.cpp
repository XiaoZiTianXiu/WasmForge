// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshOps.h"

#include "Algo/Find.h"
#include "Animation/Skeleton.h"
#include "Components.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/Texture2D.h"
#include "GeometryScript/GeometryScriptSelectionTypes.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshBakeFunctions.h"
#include "GeometryScript/MeshBoneWeightFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/PointSetFunctions.h"
#include "GPUSkinPublicDefs.h"
#include "MeshOps/UnrealCanvasMeshSelection.h"
#include "Misc/DefaultValueHelper.h"
#include "Selections/MeshConnectedComponents.h"
#include "UDynamicMesh.h"
#include "UObject/EnumProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "VertexConnectedComponents.h"

namespace UE::UnrealCanvasBridge::MeshOps
{
namespace
{
	/** The allowlist: libraries whose mesh functions are offered (one mesh
	 *  edited, or read and other meshes written or values reported; other
	 *  meshes and textures read). Key is the stable prefix of op ids; Label is the group users see.
	 *  Looked up by path so a library missing from an engine version is skipped
	 *  rather than breaking the build. Ops run on a worker thread without the GC
	 *  lock (see FBoundMeshOp::Invoke): only add a library whose mesh functions
	 *  create, load and change no UObjects, other than the meshes of a list
	 *  output (a split's parts), whose ops run on the game thread. */
	struct FLibrary
	{
		const TCHAR* ClassPath;
		const TCHAR* Key;
		const TCHAR* Label;
		/** Its functions add geometry, so they can start from an empty mesh. */
		bool bCreatesGeometry = false;
		/** Its functions work on mesh data a .glb does not carry; only the sidecar takes it to the next op. */
		bool bSidecarOnlyData = false;
		/** Its functions read the mesh and make a selection, which is their result. */
		bool bSelects = false;
		/** Its functions read the mesh and report values, which are their result (queries). */
		bool bQueries = false;
	};

	const FLibrary GLibraries[] = {
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshPrimitiveFunctions"), TEXT("Primitives"), TEXT("Primitives"), /*bCreatesGeometry*/ true },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshUVFunctions"), TEXT("UVs"), TEXT("UVs") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_RemeshingFunctions"), TEXT("Remesh"), TEXT("Remeshing") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSimplifyFunctions"), TEXT("Simplify"), TEXT("Simplification") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshNormalsFunctions"), TEXT("Normals"), TEXT("Normals") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshRepairFunctions"), TEXT("Repair"), TEXT("Repair") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSubdivideFunctions"), TEXT("Subdivide"), TEXT("Subdivision") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshVoxelFunctions"), TEXT("Voxel"), TEXT("Voxel") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshDeformFunctions"), TEXT("Deform"), TEXT("Deformation") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshModelingFunctions"), TEXT("Modeling"), TEXT("Modeling") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshBooleanFunctions"), TEXT("Boolean"), TEXT("Booleans") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshTransformFunctions"), TEXT("Transform"), TEXT("Transforms") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshVertexColorFunctions"), TEXT("VertexColors"), TEXT("Vertex Colors") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshMaterialFunctions"), TEXT("Materials"), TEXT("Material IDs") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshPolygroupFunctions"), TEXT("PolyGroups"), TEXT("PolyGroups"), false, /*bSidecarOnlyData*/ true },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSculptLayersFunctions"), TEXT("SculptLayers"), TEXT("Sculpt Layers"), false, /*bSidecarOnlyData*/ true },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshBasicEditFunctions"), TEXT("BasicEdits"), TEXT("Basic Edits") },
		// Hulls and splits: they write other meshes and leave the one they read as it was.
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_ContainmentFunctions"), TEXT("Containment"), TEXT("Containment") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshDecompositionFunctions"), TEXT("Decomposition"), TEXT("Decomposition") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSelectionFunctions"), TEXT("Selection"), TEXT("Selection"), false, false, /*bSelects*/ true },
		// Queries: they read the mesh and report values (bounds, counts, distances).
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshQueryFunctions"), TEXT("Query"), TEXT("Queries"), false, false, false, /*bQueries*/ true },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSelectionQueryFunctions"), TEXT("SelectionQuery"), TEXT("Selection Queries"), false, false, false, /*bQueries*/ true },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshComparisonFunctions"), TEXT("Comparison"), TEXT("Comparison"), false, false, false, /*bQueries*/ true },
		// Bones and bone weights of a skinned mesh: transfer weights from another
		// mesh, skin to a skeleton, copy or discard bones, weight profiles, and bone queries.
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshBoneWeightFunctions"), TEXT("BoneWeights"), TEXT("Bone Weights") },
		// Lists, paths and polygons: their functions take no mesh (meshless ops).
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_ListUtilityFunctions"), TEXT("Lists"), TEXT("Lists") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_VectorMathFunctions"), TEXT("ListMath"), TEXT("List Math") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_PolyPathFunctions"), TEXT("Paths"), TEXT("Paths") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_SimplePolygonFunctions"), TEXT("Polygon"), TEXT("Polygon") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_PolygonListFunctions"), TEXT("Polygons"), TEXT("Polygon Lists") },
		{ TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_PointSetSamplingFunctions"), TEXT("Points"), TEXT("Point Sets") },
	};

	/** Functions reflection would offer that do not work as ops. */
	const TCHAR* const GNotOffered[] = {
		// It sets a UV channel of the mesh it writes, so it reads that mesh first;
		// the meshes an op writes start blank.
		TEXT("UVs.CopyMeshToMeshUVLayer"),
		// The mesh it writes is a copy of the one it reads, which is the op's input already.
		TEXT("Decomposition.CopyMeshToMesh"),
		// Deprecated in C++ for GetBoneInfo, without the Blueprint metadata that says so.
		TEXT("BoneWeights.GetBoneIndex"),
		// A skeleton input is a mesh's bones, so this would be CopyBonesFromMesh.
		TEXT("BoneWeights.CopyBonesFromSkeleton"),
	};

	/** Ops whose function takes a selection and treats an empty one as the
	 *  whole mesh: their selection input is optional. Every other function that
	 *  takes a selection does nothing with an empty one (it edits only what is
	 *  selected), so its selection input is required. Checked against the
	 *  GeometryScript implementations. */
	const TCHAR* const GWholeMeshWhenSelectionEmpty[] = {
		TEXT("UVs.TranslateMeshUVs"),
		TEXT("UVs.ScaleMeshUVs"),
		TEXT("UVs.RotateMeshUVs"),
		TEXT("UVs.ApplyTexelDensityUVScaling"),
		TEXT("UVs.RecomputeMeshUVs"),
		TEXT("UVs.LayoutMeshUVs"),
		TEXT("UVs.SetMeshUVsFromPlanarProjection"),
		TEXT("UVs.SetMeshUVsFromBoxProjection"),
		TEXT("UVs.SetMeshUVsFromCylinderProjection"),
		TEXT("Subdivide.ApplySelectiveTessellation"),
		TEXT("Deform.ApplyPerlinNoiseToMesh2"),
		TEXT("Deform.ApplyIterativeSmoothingToMesh"),
		TEXT("Modeling.ApplyMeshLinearExtrudeFaces"),
		TEXT("Modeling.ApplyMeshOffsetFaces"),
		TEXT("Modeling.ApplyMeshInsetOutsetFaces"),
		TEXT("VertexColors.BlurMeshVertexColors"),
		TEXT("VertexColors.TransferVertexColorsFromMesh"),
		TEXT("UVs.TransferMeshUVsByProjection"),
		TEXT("Deform.ApplyDisplaceFromTextureMap"),
		TEXT("Containment.ComputeMeshConvexHull"),
		TEXT("Containment.ComputeMeshOrientedBox"),
		TEXT("UVs.GetMeshUVSizeInfo"),
	};

	/** Ops whose selection parameter stays empty (the whole mesh) rather than
	 *  being an input: GeometryScript mishandles a selection there. */
	const TCHAR* const GSelectionNotOffered[] = {
		// The transfer sizes a per-vertex array by the selection and indexes it by
		// vertex ID: a fatal check, or with Inpaint Weights a write out of bounds.
		TEXT("BoneWeights.TransferBoneWeightsFromMesh"),
	};

	/** Params left at their defaults, not offered: other values crash GeometryScript. */
	struct FPinnedParam
	{
		const TCHAR* OpId;
		const TCHAR* Param;
	};

	const FPinnedParam GPinnedParams[] = {
		// OnlyBoundAndParents and OnlyBoundAndRoot walk up from each bound bone with
		// a lookup that fails a fatal check when the root bone itself is bound.
		{ TEXT("BoneWeights.CopyBonesFromMesh"), TEXT("Options.BonesToCopyFromSource") },
	};

	bool IsPinnedParam(const FString& OpId, const FString& Param)
	{
		return Algo::FindByPredicate(GPinnedParams, [&OpId, &Param](const FPinnedParam& P)
		{
			return OpId.Equals(P.OpId, ESearchCase::CaseSensitive) && Param.Equals(P.Param, ESearchCase::CaseSensitive);
		}) != nullptr;
	}

	/** Longest name a param takes. GeometryScript makes longer names from some (a
	 *  skin weight profile's attribute is "SkinWeights-<name>"), and an FName of
	 *  NAME_SIZE characters or more is a fatal check. */
	constexpr int32 MaxNameParamLength = 256;

	/** The value of Fn's parameter Name in Buffer, read as T, which the caller knows it to be. */
	template <typename T>
	T ParamValue(const UFunction* Fn, const uint8* Buffer, const TCHAR* Name)
	{
		const FProperty* P = Fn->FindPropertyByName(Name);
		return P ? *P->ContainerPtrToValuePtr<T>(Buffer) : T();
	}

	/** How many distinct keys Mesh's triangles have, at least one. */
	int32 CountDistinct(const UE::Geometry::FDynamicMesh3& Mesh, TFunctionRef<int32(int32)> KeyOf)
	{
		TSet<int32> Keys;
		for (const int32 Tid : Mesh.TriangleIndicesItr())
		{
			Keys.Add(KeyOf(Tid));
		}
		return FMath::Max(Keys.Num(), 1);
	}

	/**
	 * How many meshes a split will make, counted the way its GeometryScript
	 * function splits (one per island, per group of touching or overlapping
	 * vertices, per material ID, per PolyGroup; at least one). A split makes a
	 * UObject per part on the game thread, so one that would make more than
	 * MaxWrittenMeshes is refused before it runs. A function that makes a list
	 * of meshes without a counter here is not offered. Count is 0 when the
	 * function will fail anyway (a PolyGroup layer the mesh lacks).
	 */
	struct FPartCounter
	{
		const TCHAR* OpId;
		int32 (*Count)(const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer);
	};

	const FPartCounter GPartCounters[] = {
		{ TEXT("Decomposition.SplitMeshByComponents"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction*, const uint8*)
		{
			UE::Geometry::FMeshConnectedComponents Components(&Mesh);
			Components.FindConnectedTriangles();
			return FMath::Max(Components.Num(), 1);
		} },
		{ TEXT("Decomposition.SplitMeshByVertexOverlap"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			const double Threshold = FMath::Max(ParamValue<double>(Fn, Buffer, TEXT("ConnectVerticesThreshold")), UE_DOUBLE_KINDA_SMALL_NUMBER);
			UE::Geometry::FVertexConnectedComponents Components(Mesh.MaxVertexID());
			Components.ConnectTriangles(Mesh);
			Components.ConnectCloseVertices(Mesh, Threshold, 2);
			return CountDistinct(Mesh, [&Components, &Mesh](int32 Tid) { return Components.GetComponent(Mesh.GetTriangle(Tid).A); });
		} },
		{ TEXT("Decomposition.SplitMeshByMaterialIDs"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction*, const uint8*)
		{
			const UE::Geometry::FDynamicMeshMaterialAttribute* Ids = Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;
			return Ids ? CountDistinct(Mesh, [Ids](int32 Tid) { return Ids->GetValue(Tid); }) : 1;
		} },
		{ TEXT("Decomposition.SplitMeshByPolygroups"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			// The layer FPolygroupSet reads: the mesh's own groups, or an extended layer.
			const FGeometryScriptGroupLayer Layer = ParamValue<FGeometryScriptGroupLayer>(Fn, Buffer, TEXT("GroupLayer"));
			if (Layer.bDefaultLayer)
			{
				return Mesh.HasTriangleGroups() ? CountDistinct(Mesh, [&Mesh](int32 Tid) { return Mesh.GetTriangleGroup(Tid); }) : 0;
			}
			const bool bHasLayer = Mesh.HasAttributes() && Layer.ExtendedLayerIndex >= 0 && Layer.ExtendedLayerIndex < Mesh.Attributes()->NumPolygroupLayers();
			const UE::Geometry::FDynamicMeshPolygroupAttribute* Groups = bHasLayer ? Mesh.Attributes()->GetPolygroupLayer(Layer.ExtendedLayerIndex) : nullptr;
			return Groups ? CountDistinct(Mesh, [Groups](int32 Tid) { return Groups->GetValue(Tid); }) : 0;
		} },
	};

	const FPartCounter* FindPartCounter(const FString& OpId)
	{
		return Algo::FindByPredicate(GPartCounters, [&OpId](const FPartCounter& C) { return OpId.Equals(C.OpId, ESearchCase::CaseSensitive); });
	}

	/** Most weights geodesic binding may keep: a float per vertex ID and bone, in an
	 *  array indexed in int32. 2 GB. */
	constexpr int64 MaxGeodesicWeights = int64(1) << 29;

	/** Most grid cells geodesic binding may visit to seed its bones' distances. */
	constexpr double MaxGeodesicSeedCells = 1e9;

	/**
	 * A check of the mesh and bound arguments just before an op runs, for cases
	 * GeometryScript turns into a fatal check or a hang. Returns why the op
	 * cannot run, empty when it can.
	 */
	struct FRunCheck
	{
		const TCHAR* OpId;
		FString (*Check)(const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer);
	};

	/** Most vertices a primitive built from a list may make. */
	constexpr int64 MaxPrimitiveVertices = 1000000;

	/** Most points of a polygon GeometryScript fills by ear clipping (a cap), which
	 *  takes the square or cube of the points in time. */
	constexpr int32 MaxEarClipPoints = 2000;

	/** Most points over the polygons a clipping op reads (booleans, offsets). */
	constexpr int32 MaxClipPoints = 20000;

	/** The list Fn's parameter Name holds in Buffer, copied; empty when there is none. */
	FMeshDataValue DataArg(const UFunction* Fn, const uint8* Buffer, const TCHAR* Name)
	{
		FMeshDataValue Value;
		const FProperty* P = Fn->FindPropertyByName(Name);
		if (!P)
		{
			return Value;
		}
		if (const TOptional<FMeshDataParam> Type = ClassifyDataParam(P))
		{
			ReadDataParam(*Type, P->ContainerPtrToValuePtr<void>(Buffer), Value);
		}
		return Value;
	}

	/** How many items Fn's list parameter Name holds in Buffer, without copying it; 0 when there is none. */
	int64 DataNumArg(const UFunction* Fn, const uint8* Buffer, const TCHAR* Name)
	{
		const FProperty* P = Fn->FindPropertyByName(Name);
		if (!P)
		{
			return 0;
		}
		const TOptional<FMeshDataParam> Type = ClassifyDataParam(P);
		return Type ? DataParamNum(*Type, P->ContainerPtrToValuePtr<void>(Buffer)) : 0;
	}

	/** Every list Fn reads, from Buffer: its by-value and by-reference list params. */
	TArray<FMeshDataValue> DataInputArgs(const UFunction* Fn, const uint8* Buffer)
	{
		TArray<FMeshDataValue> Values;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const TOptional<FMeshDataParam> Type = ClassifyDataParam(*It);
			if (Type && IsDataInputParam(*It))
			{
				ReadDataParam(*Type, It->ContainerPtrToValuePtr<void>(Buffer), Values.AddDefaulted_GetRef());
			}
		}
		return Values;
	}

	/** Why Points cannot be a primitive's profile, or empty: fewer than MinPoints, or all at one place. */
	template <typename PointType>
	FString CheckProfile(const TArray<PointType>& Points, int32 MinPoints, const TCHAR* What)
	{
		if (Points.Num() < MinPoints)
		{
			return FString::Printf(TEXT("the %s needs at least %d points, and has %d."), What, MinPoints, Points.Num());
		}
		if (!Points.ContainsByPredicate([&Points](const PointType& P) { return P != Points[0]; }))
		{
			return FString::Printf(TEXT("the %s's points are all at one place."), What);
		}
		return FString();
	}

	FString CheckVertexBudget(int64 Vertices)
	{
		return Vertices > MaxPrimitiveVertices
			? FString::Printf(TEXT("it would make %lld vertices; at most %lld."), Vertices, MaxPrimitiveVertices) : FString();
	}

	FString CheckEarClip(int32 Points, const TCHAR* What)
	{
		return Points > MaxEarClipPoints
			? FString::Printf(TEXT("a capped %s may have at most %d points (its caps are filled by ear clipping), and it has %d."), What, MaxEarClipPoints, Points)
			: FString();
	}

	/** A sweep's profile along its path: a looped one needs 3 path points (2 would join it to itself). */
	FString CheckSweep(int32 ProfilePoints, int32 PathPoints, bool bLoop, bool bCapped, const TCHAR* What)
	{
		if (PathPoints < (bLoop ? 3 : 2))
		{
			return FString::Printf(TEXT("a %s sweep path needs at least %d points, and has %d."), bLoop ? TEXT("looped") : TEXT("open"), bLoop ? 3 : 2, PathPoints);
		}
		FString Why = CheckVertexBudget(int64(ProfilePoints) * (PathPoints + (bLoop ? 1 : 0)));
		if (Why.IsEmpty() && bCapped && !bLoop)
		{
			Why = CheckEarClip(ProfilePoints, What);
		}
		return Why;
	}

	/** A revolve's profile, steps and caps. A partial revolve (under 360 degrees) is capped when bCapped. */
	FString CheckRevolve(const TArray<FVector2D>& Profile, int32 MinPoints, int32 Steps, const FGeometryScriptRevolveOptions& Options, bool bCapped, bool bAlwaysPartial)
	{
		FString Why = CheckProfile(Profile, MinPoints, TEXT("profile"));
		if (Why.IsEmpty())
		{
			Why = CheckVertexBudget(int64(Profile.Num()) * (int64(FMath::Max(Steps, 2)) + 1));
		}
		if (Why.IsEmpty() && bCapped && (bAlwaysPartial || Options.RevolveDegrees < 360.0f))
		{
			Why = CheckEarClip(Profile.Num(), TEXT("partial revolve"));
		}
		return Why;
	}

	/** Polygons a clipping op reads (booleans, offsets): each outline and hole a real
	 *  polygon, each hole within its outline's box, and at most MaxClipPoints points. */
	FString CheckClipInputs(const UFunction* Fn, const uint8* Buffer)
	{
		// Counted before the lists are copied for the checks below.
		int64 Points = 0;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const TOptional<FMeshDataParam> Type = ClassifyDataParam(*It);
			Points += Type && IsDataInputParam(*It) ? DataParamNum(*Type, It->ContainerPtrToValuePtr<void>(Buffer)) : 0;
		}
		if (Points > MaxClipPoints)
		{
			return FString::Printf(TEXT("the polygons have %lld points; at most %d."), Points, MaxClipPoints);
		}
		for (const FMeshDataValue& Value : DataInputArgs(Fn, Buffer))
		{
			for (int32 I = 0; I < Value.Polygons.Num(); ++I)
			{
				const UE::Geometry::FGeneralPolygon2d& Polygon = Value.Polygons[I];
				const FBox2D Outer(Polygon.GetOuter().GetVertices());
				if (Polygon.GetOuter().VertexCount() < 3 || Outer.GetSize().GetMin() <= 0.0)
				{
					return FString::Printf(TEXT("polygon %d's outline needs at least 3 points that span an area."), I);
				}
				for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
				{
					if (Hole.VertexCount() < 3 || !Outer.IsInside(FBox2D(Hole.GetVertices())))
					{
						return FString::Printf(TEXT("a hole of polygon %d is not within its outline (or has fewer than 3 points)."), I);
					}
				}
			}
		}
		return FString();
	}

	/** Lists an op combines item by item must be as long as each other. */
	FString CheckSameLengths(const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
	{
		int64 First = INDEX_NONE;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const TOptional<FMeshDataParam> Type = ClassifyDataParam(*It);
			if (!Type || !IsDataInputParam(*It))
			{
				continue;
			}
			const int64 Num = DataParamNum(*Type, It->ContainerPtrToValuePtr<void>(Buffer));
			if (First == INDEX_NONE)
			{
				First = Num;
			}
			else if (Num != First)
			{
				return FString::Printf(TEXT("its lists have %lld and %lld items; they combine item by item, so they must be as long."), First, Num);
			}
		}
		return FString();
	}

	/** A list with one item per vertex ID, as GeometryScript reads it (IDs of removed vertices included). */
	FString CheckPerVertex(const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer, const TCHAR* Name)
	{
		const int64 Num = DataNumArg(Fn, Buffer, Name);
		return Num != Mesh.MaxVertexID()
			? FString::Printf(TEXT("the %s list has %lld items, and the mesh has %d vertex IDs: it needs one item per vertex ID."), Name, Num, Mesh.MaxVertexID())
			: FString();
	}

	/** IDs that each name an element of Mesh, once. GeometryScript's element lookups are unchecked. */
	FString CheckElementIds(const UE::Geometry::FDynamicMesh3& Mesh, const TArray<int32>& Ids, EGeometryScriptMeshSelectionType Type)
	{
		TSet<int32> Seen;
		for (const int32 Id : Ids)
		{
			const bool bValid = Type == EGeometryScriptMeshSelectionType::Vertices ? Mesh.IsVertex(Id)
				: Type == EGeometryScriptMeshSelectionType::Edges ? Mesh.IsEdge(Id)
				: Type == EGeometryScriptMeshSelectionType::Triangles ? Mesh.IsTriangle(Id) : true;
			bool bDuplicate = false;
			Seen.Add(Id, &bDuplicate);
			if (!bValid || bDuplicate)
			{
				return FString::Printf(TEXT("ID %d is %s."), Id, bDuplicate ? TEXT("in the list twice") : TEXT("not an element of the mesh"));
			}
		}
		return FString();
	}

	const FRunCheck GRunChecks[] = {
		// Primitives built from lists: their size, caps, and degenerate profiles.
		{ TEXT("Primitives.AppendSimpleExtrudePolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Polygon = DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s;
			FString Why = CheckProfile(Polygon, 3, TEXT("polygon"));
			if (Why.IsEmpty())
			{
				Why = CheckVertexBudget(int64(Polygon.Num()) * (int64(ParamValue<int32>(Fn, Buffer, TEXT("HeightSteps"))) + 2));
			}
			return Why.IsEmpty() && ParamValue<bool>(Fn, Buffer, TEXT("bCapped")) ? CheckEarClip(Polygon.Num(), TEXT("extrusion")) : Why;
		} },
		{ TEXT("Primitives.AppendRevolvePolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const FGeometryScriptRevolveOptions Options = ParamValue<FGeometryScriptRevolveOptions>(Fn, Buffer, TEXT("RevolveOptions"));
			return CheckRevolve(DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s, 3, ParamValue<int32>(Fn, Buffer, TEXT("Steps")), Options,
				Options.bFillPartialRevolveEndcaps, /*bAlwaysPartial*/ false);
		} },
		{ TEXT("Primitives.AppendSpiralRevolvePolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const FGeometryScriptRevolveOptions Options = ParamValue<FGeometryScriptRevolveOptions>(Fn, Buffer, TEXT("RevolveOptions"));
			return CheckRevolve(DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s, 3, ParamValue<int32>(Fn, Buffer, TEXT("Steps")), Options,
				Options.bFillPartialRevolveEndcaps, /*bAlwaysPartial*/ true);
		} },
		{ TEXT("Primitives.AppendRevolvePath"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Path = DataArg(Fn, Buffer, TEXT("PathVertices")).Vector2s;
			// Points within 0.1 of the axis are welded to it: with all of them there, nothing is left.
			if (!Path.ContainsByPredicate([](const FVector2D& P) { return FMath::Abs(P.X) >= 0.1; }))
			{
				return FString(TEXT("every path point is within 0.1 of the axis (X 0), where they are welded away: move the path off the axis."));
			}
			const FGeometryScriptRevolveOptions Options = ParamValue<FGeometryScriptRevolveOptions>(Fn, Buffer, TEXT("RevolveOptions"));
			return CheckRevolve(Path, 2, ParamValue<int32>(Fn, Buffer, TEXT("Steps")), Options, ParamValue<bool>(Fn, Buffer, TEXT("bCapped")), false);
		} },
		{ TEXT("Primitives.AppendSimpleSweptPolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Polygon = DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s;
			const FString Why = CheckProfile(Polygon, 3, TEXT("polygon"));
			return !Why.IsEmpty() ? Why : CheckSweep(Polygon.Num(), int32(FMath::Min<int64>(DataNumArg(Fn, Buffer, TEXT("SweepPath")), MAX_int32)),
				ParamValue<bool>(Fn, Buffer, TEXT("bLoop")), ParamValue<bool>(Fn, Buffer, TEXT("bCapped")), TEXT("sweep"));
		} },
		{ TEXT("Primitives.AppendSweepPolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Polygon = DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s;
			const FString Why = CheckProfile(Polygon, 3, TEXT("polygon"));
			return !Why.IsEmpty() ? Why : CheckSweep(Polygon.Num(), int32(FMath::Min<int64>(DataNumArg(Fn, Buffer, TEXT("SweepPath")), MAX_int32)),
				ParamValue<bool>(Fn, Buffer, TEXT("bLoop")), ParamValue<bool>(Fn, Buffer, TEXT("bCapped")), TEXT("sweep"));
		} },
		{ TEXT("Primitives.AppendSweepPolyline"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Polyline = DataArg(Fn, Buffer, TEXT("PolylineVertices")).Vector2s;
			const FString Why = CheckProfile(Polyline, 2, TEXT("polyline"));
			return !Why.IsEmpty() ? Why : CheckSweep(Polyline.Num(), int32(FMath::Min<int64>(DataNumArg(Fn, Buffer, TEXT("SweepPath")), MAX_int32)),
				ParamValue<bool>(Fn, Buffer, TEXT("bLoop")), /*bCapped*/ false, TEXT("sweep"));
		} },
		{ TEXT("Primitives.AppendTriangulatedPolygon"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// The plain fill tests every triangle against the polygon; the
			// self-intersecting one builds an arrangement whose cell lookups grow
			// as the polygon shrinks.
			const TArray<FVector2D> Polygon = DataArg(Fn, Buffer, TEXT("PolygonVertices")).Vector2s;
			const FString Why = CheckProfile(Polygon, 3, TEXT("polygon"));
			if (!Why.IsEmpty())
			{
				return Why;
			}
			if (ParamValue<bool>(Fn, Buffer, TEXT("bAllowSelfIntersections")))
			{
				if (Polygon.Num() > 1000)
				{
					return FString::Printf(TEXT("a polygon that may cross itself can have at most 1000 points, and it has %d."), Polygon.Num());
				}
				if (FBox2D(Polygon).GetSize().GetMax() < 1.0e-3)
				{
					return FString(TEXT("a polygon that may cross itself must span at least 0.001."));
				}
				return FString();
			}
			return Polygon.Num() > MaxClipPoints ? FString::Printf(TEXT("the polygon can have at most %d points, and it has %d."), MaxClipPoints, Polygon.Num()) : FString();
		} },
		{ TEXT("Primitives.AppendTriangulatedPolygon3D"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector> Polygon = DataArg(Fn, Buffer, TEXT("PolygonVertices3D")).Vector3s;
			const FString Why = CheckProfile(Polygon, 3, TEXT("polygon"));
			return !Why.IsEmpty() ? Why : Polygon.Num() > MaxEarClipPoints
				? FString::Printf(TEXT("the polygon is filled by ear clipping, so it can have at most %d points, and it has %d."), MaxEarClipPoints, Polygon.Num()) : FString();
		} },
		{ TEXT("Primitives.AppendDelaunayTriangulation2D"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// Each constrained edge clears and refills the triangles it crosses.
			const int64 Positions = DataNumArg(Fn, Buffer, TEXT("VertexPositions"));
			const int64 Edges = DataNumArg(Fn, Buffer, TEXT("ConstrainedEdges"));
			if (Positions < 3)
			{
				return FString::Printf(TEXT("it needs at least 3 positions, and has %lld."), Positions);
			}
			if (Positions > MaxPrimitiveVertices)
			{
				return FString::Printf(TEXT("it takes at most %lld positions, and has %lld."), MaxPrimitiveVertices, Positions);
			}
			return Edges > 0 && (Positions > 10000 || Edges > 10000)
				? FString::Printf(TEXT("with constrained edges it takes at most 10000 positions and 10000 edges (it has %lld and %lld)."), Positions, Edges) : FString();
		} },
		{ TEXT("Primitives.AppendVoronoiDiagram2D"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// A cell has about six corners: bound the vertices it makes.
			const int64 Sites = DataNumArg(Fn, Buffer, TEXT("VoronoiSites"));
			return Sites > MaxDataItems ? FString::Printf(TEXT("it takes at most %d sites, and has %lld."), MaxDataItems, Sites) : FString();
		} },
		{ TEXT("Primitives.AppendPolygonListTriangulation"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// A failed fill falls back to a pass over every triangle per edge.
			const int64 Points = DataNumArg(Fn, Buffer, TEXT("PolygonList"));
			if (Points > MaxDataItems)
			{
				return FString::Printf(TEXT("the polygons have %lld points; at most %d."), Points, MaxDataItems);
			}
			const FMeshDataValue Polygons = DataArg(Fn, Buffer, TEXT("PolygonList"));
			for (int32 I = 0; I < Polygons.Polygons.Num(); ++I)
			{
				FMeshDataValue One;
				One.Kind = EUnrealCanvasMeshDataKind::Polygons;
				One.Polygons.Add(Polygons.Polygons[I]);
				if (One.NumPoints() > 10000)
				{
					return FString::Printf(TEXT("polygon %d has %lld points (outline and holes); at most 10000."), I, One.NumPoints());
				}
			}
			return FString();
		} },
		// Polygon clipping (booleans, offsets).
		{ TEXT("Polygons.PolygonsUnion"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsDifference"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsIntersection"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsExclusiveOr"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsOffset"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsOffsets"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsMorphologyOpen"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.PolygonsMorphologyClose"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer) { return CheckClipInputs(Fn, Buffer); } },
		{ TEXT("Polygons.CreatePolygonsFromPathOffset"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<FVector2D> Path = DataArg(Fn, Buffer, TEXT("Path")).Vector2s;
			const FString Why = CheckProfile(Path, 2, TEXT("path"));
			return !Why.IsEmpty() ? Why : Path.Num() > MaxClipPoints
				? FString::Printf(TEXT("the path can have at most %d points, and it has %d."), MaxClipPoints, Path.Num()) : FString();
		} },
		// List math item by item.
		{ TEXT("ListMath.VectorDot"), &CheckSameLengths },
		{ TEXT("ListMath.VectorCross"), &CheckSameLengths },
		{ TEXT("ListMath.VectorBlend"), &CheckSameLengths },
		{ TEXT("ListMath.VectorBlendInPlace"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarVectorMultiply"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarVectorMultiplyInPlace"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarBlend"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarBlendInPlace"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarMultiply"), &CheckSameLengths },
		{ TEXT("ListMath.ScalarMultiplyInPlace"), &CheckSameLengths },
		// Point sets.
		{ TEXT("Points.KMeansClusterToIDs"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// Each iteration measures every point against every cluster.
			const FGeometryScriptPointClusteringOptions Options = ParamValue<FGeometryScriptPointClusteringOptions>(Fn, Buffer, TEXT("Options"));
			const int64 Points = DataNumArg(Fn, Buffer, TEXT("Points"));
			const int64 Work = Points * FMath::Min<int64>(Options.TargetNumClusters, Points) * Options.MaxIterations;
			return Work > 2000000000ll ? FString::Printf(TEXT("%lld points in %d clusters over %d iterations is too much work; use fewer of one."),
				Points, Options.TargetNumClusters, Options.MaxIterations) : FString();
		} },
		{ TEXT("Points.GetPointsFromIndexList"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			const int64 Points = DataNumArg(Fn, Buffer, TEXT("AllPoints"));
			for (const int32 Index : DataArg(Fn, Buffer, TEXT("Indices")).Indices)
			{
				if (Index < 0 || Index >= Points)
				{
					return FString::Printf(TEXT("index %d is not one of the %lld points."), Index, Points);
				}
			}
			return FString();
		} },
		{ TEXT("Points.MakeBoundingBoxFromPoints"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			return DataNumArg(Fn, Buffer, TEXT("Points")) == 0 ? FString(TEXT("it needs at least one point.")) : FString();
		} },
		// Per-vertex and per-triangle lists, and element IDs, against the mesh.
		{ TEXT("BasicEdits.SetAllMeshVertexPositions"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			return CheckPerVertex(Mesh, Fn, Buffer, TEXT("PositionList"));
		} },
		{ TEXT("Normals.SetMeshPerVertexNormals"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			return CheckPerVertex(Mesh, Fn, Buffer, TEXT("VertexNormalList"));
		} },
		{ TEXT("Normals.SetMeshPerVertexTangents"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			const FString Why = CheckPerVertex(Mesh, Fn, Buffer, TEXT("TangentXList"));
			return !Why.IsEmpty() ? Why : CheckPerVertex(Mesh, Fn, Buffer, TEXT("TangentYList"));
		} },
		{ TEXT("VertexColors.SetMeshPerVertexColors"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			return CheckPerVertex(Mesh, Fn, Buffer, TEXT("VertexColorList"));
		} },
		{ TEXT("Boolean.ApplyMeshIsoCurves"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			// A list of another length only logs an error, and the cut then reads past its end.
			return CheckPerVertex(Mesh, Fn, Buffer, TEXT("PerVertexValue"));
		} },
		{ TEXT("Materials.SetAllTriangleMaterialIDs"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			const TArray<int32> Ids = DataArg(Fn, Buffer, TEXT("TriangleMaterialIDList")).Indices;
			if (Ids.Num() != Mesh.MaxTriangleID())
			{
				return FString::Printf(TEXT("the list has %d items, and the mesh has %d triangle IDs: it needs one material ID per triangle ID."), Ids.Num(), Mesh.MaxTriangleID());
			}
			return Ids.ContainsByPredicate([](int32 Id) { return Id < 0; }) ? FString(TEXT("material IDs cannot be negative.")) : FString();
		} },
		{ TEXT("Materials.SetMaterialIDOnTriangles"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			// It stops at the first bad ID, after setting the ones before.
			return CheckElementIds(Mesh, DataArg(Fn, Buffer, TEXT("TriangleIDList")).Indices, EGeometryScriptMeshSelectionType::Triangles);
		} },
		{ TEXT("BasicEdits.DeleteTrianglesFromMesh"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			return CheckElementIds(Mesh, DataArg(Fn, Buffer, TEXT("TriangleList")).Indices, EGeometryScriptMeshSelectionType::Triangles);
		} },
		{ TEXT("BasicEdits.AppendMeshTransformed"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			// One copy of the appended mesh per transform.
			const FObjectPropertyBase* AppendParam = CastField<FObjectPropertyBase>(Fn->FindPropertyByName(TEXT("AppendMesh")));
			const UDynamicMesh* Append = AppendParam ? Cast<UDynamicMesh>(AppendParam->GetObjectPropertyValue_InContainer(Buffer)) : nullptr;
			int64 Appended = 0;
			if (Append)
			{
				Append->ProcessMesh([&Appended](const UE::Geometry::FDynamicMesh3& M) { Appended = M.TriangleCount(); });
			}
			const int64 Triangles = Mesh.TriangleCount() + Appended * DataNumArg(Fn, Buffer, TEXT("AppendTransforms"));
			return Triangles > 20000000ll ? FString::Printf(TEXT("it would make a mesh of %lld triangles; at most 20000000."), Triangles) : FString();
		} },
		{ TEXT("SculptLayers.SetSculptLayerWeightsArray"), [](const UE::Geometry::FDynamicMesh3&, const UFunction* Fn, const uint8* Buffer)
		{
			// Layers are rescaled by the active layer's weight: a tiny one makes them infinite.
			for (const double W : DataArg(Fn, Buffer, TEXT("Weights")).Scalars)
			{
				if (FMath::Abs(W) > 100.0 || (W != 0.0 && FMath::Abs(W) < 1.0e-6))
				{
					return FString::Printf(TEXT("weight %g is outside -100 to 100, or so close to 0 that it should be 0."), W);
				}
			}
			return FString();
		} },
		{ TEXT("Selection.ConvertIndexArrayToMeshSelection"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			return CheckElementIds(Mesh, DataArg(Fn, Buffer, TEXT("IndexArray")).Indices, ParamValue<EGeometryScriptMeshSelectionType>(Fn, Buffer, TEXT("SelectionType")));
		} },
		{ TEXT("Selection.ConvertIndexListToMeshSelection"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			// GeometryScript reads the IDs as the list's own type, then converts: check
			// them as that (an edge ID is looked up unchecked).
			const FMeshDataValue List = DataArg(Fn, Buffer, TEXT("IndexList"));
			switch (List.IndexType)
			{
			case EGeometryScriptIndexType::Triangle: return CheckElementIds(Mesh, List.Indices, EGeometryScriptMeshSelectionType::Triangles);
			case EGeometryScriptIndexType::Edge: return CheckElementIds(Mesh, List.Indices, EGeometryScriptMeshSelectionType::Edges);
			case EGeometryScriptIndexType::Vertex: return CheckElementIds(Mesh, List.Indices, EGeometryScriptMeshSelectionType::Vertices);
			case EGeometryScriptIndexType::MaterialID:
				// Matched against every triangle, ID by ID.
				return List.Num() > 1024 ? FString::Printf(TEXT("a list of material IDs can have at most 1024, and it has %d."), List.Num()) : FString();
			case EGeometryScriptIndexType::PolygroupID:
				return FString();
			default:
				return FString(TEXT("its index list has type Any, which it cannot convert: give the list a type (indexType), or use ConvertIndexArrayToMeshSelection."));
			}
		} },
		// Geodesic binding voxelizes the triangles' bounds: with no triangles, or all
		// at one point, its grid gets negative dimensions, a fatal check. It keeps a
		// weight per vertex ID and bone. It seeds each bone by visiting every grid
		// cell of the box around the bone and its children, so a skeleton far larger
		// than the mesh runs for hours.
		{ TEXT("BoneWeights.ComputeSmoothBoneWeights"), [](const UE::Geometry::FDynamicMesh3& Mesh, const UFunction* Fn, const uint8* Buffer)
		{
			const FGeometryScriptSmoothBoneWeightsOptions Options = ParamValue<FGeometryScriptSmoothBoneWeightsOptions>(Fn, Buffer, TEXT("Options"));
			const FObjectPropertyBase* SkeletonParam = CastField<FObjectPropertyBase>(Fn->FindPropertyByName(TEXT("Skeleton")));
			const USkeleton* Skeleton = SkeletonParam ? Cast<USkeleton>(SkeletonParam->GetObjectPropertyValue_InContainer(Buffer)) : nullptr;
			if (Options.DistanceWeighingType != EGeometryScriptSmoothBoneWeightsType::GeodesicVoxel || !Skeleton || Options.VoxelResolution <= 0)
			{
				return FString();
			}
			UE::Geometry::FAxisAlignedBox3d Bounds = UE::Geometry::FAxisAlignedBox3d::Empty();
			for (const int32 Tid : Mesh.TriangleIndicesItr())
			{
				Bounds.Contain(Mesh.GetTriBounds(Tid));
			}
			if (Bounds.IsEmpty() || Bounds.MaxDim() <= UE_DOUBLE_SMALL_NUMBER)
			{
				return FString(TEXT("Geodesic Voxel binding needs a mesh with triangles that span some space. Use Direct Distance."));
			}
			const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
			const int32 Bones = Ref.GetRawBoneNum();
			if (int64(Mesh.MaxVertexID()) * Bones > MaxGeodesicWeights)
			{
				return FString::Printf(TEXT("Geodesic Voxel binding of %d vertex IDs to %d bones would keep more than %lld weights. Use Direct Distance."),
					Mesh.MaxVertexID(), Bones, MaxGeodesicWeights);
			}
			// Each bone's box spans it and its children (the engine's bone fans), in the
			// skeleton's space. Parents come before their bones.
			const TArray<FTransform>& Pose = Ref.GetRawRefBonePose();
			TArray<FTransform> ComponentPose;
			TArray<FBox> Fans;
			ComponentPose.SetNum(Bones);
			Fans.SetNum(Bones);
			for (int32 Bone = 0; Bone < Bones; ++Bone)
			{
				const int32 Parent = Ref.GetRawParentIndex(Bone);
				ComponentPose[Bone] = Parent == INDEX_NONE ? Pose[Bone] : Pose[Bone] * ComponentPose[Parent];
				Fans[Bone] = FBox(ComponentPose[Bone].GetLocation(), ComponentPose[Bone].GetLocation());
				if (Parent != INDEX_NONE)
				{
					Fans[Parent] += ComponentPose[Bone].GetLocation();
				}
			}
			const double Cell = Bounds.MaxDim() / Options.VoxelResolution;
			double Cells = 0.0;
			FBox SkeletonBounds(ForceInit);
			for (const FBox& Fan : Fans)
			{
				const FVector Size = Fan.GetSize();
				Cells += (FMath::Floor(Size.X / Cell) + 2.0) * (FMath::Floor(Size.Y / Cell) + 2.0) * (FMath::Floor(Size.Z / Cell) + 2.0);
				SkeletonBounds += Fan;
			}
			if (Cells > MaxGeodesicSeedCells)
			{
				return FString::Printf(TEXT("The skeleton is %.0f times the size of the mesh, too large for Geodesic Voxel binding. ")
					TEXT("The mesh has to line up with the skeleton, at the same size and in the same pose."),
					SkeletonBounds.GetSize().GetMax() / Bounds.MaxDim());
			}
			return FString();
		} },
	};

	const FRunCheck* FindRunCheck(const FString& OpId)
	{
		return Algo::FindByPredicate(GRunChecks, [&OpId](const FRunCheck& C) { return OpId.Equals(C.OpId, ESearchCase::CaseSensitive); });
	}

	/** Limits GeometryScript does not declare (no ClampMin/ClampMax) on values
	 *  that crash the editor or exhaust its memory: a negative polygroup layer
	 *  count fails a check, and every layer is a per-vertex array. Applied and
	 *  reported like ClampMin/ClampMax. */
	struct FParamLimit
	{
		const TCHAR* OpId;
		const TCHAR* Param;
		double Min;
		double Max;
	};

	const FParamLimit GParamLimits[] = {
		{ TEXT("PolyGroups.SetNumExtendedPolygroupLayers"), TEXT("NumLayers"), 0, 64 },
		{ TEXT("SculptLayers.EnableSculptLayers"), TEXT("NumLayers"), 0, 64 },
		{ TEXT("SculptLayers.MergeSculptLayers"), TEXT("MergeLayerStart"), 0, 64 },
		{ TEXT("SculptLayers.MergeSculptLayers"), TEXT("MergeLayerNum"), 0, 64 },
		// Each repeat appends the whole input mesh again.
		{ TEXT("BasicEdits.AppendMeshRepeated"), TEXT("RepeatCount"), 0, 1000 },
		// A full revolve of fewer than 3 steps (GeometryScript makes 0 and 1 into 2)
		// joins its two segments along every edge: the mesh gets no attributes, and
		// hard normals then dereference them (an access violation).
		{ TEXT("Primitives.AppendTorus"), TEXT("MajorSteps"), 3, 1000 },
		// The binding keeps this many weights per vertex in a buffer per worker thread
		// that is never freed. A skeletal mesh takes at most MAX_TOTAL_INFLUENCES.
		{ TEXT("BoneWeights.ComputeSmoothBoneWeights"), TEXT("Options.MaxInfluences"), 1, MAX_TOTAL_INFLUENCES },
		// Geodesic binding keeps a grid of VoxelResolution^3 cells per bone per worker
		// thread, and 0 or less is a fatal check. GeometryScript's voxel ops clamp
		// their grids to 256.
		{ TEXT("BoneWeights.ComputeSmoothBoneWeights"), TEXT("Options.VoxelResolution"), 4, 256 },
		// A revolve of the full circle in fewer than 3 steps: as for the torus.
		{ TEXT("Primitives.AppendRevolvePolygon"), TEXT("Steps"), 3, 1000 },
		{ TEXT("Primitives.AppendRevolvePath"), TEXT("Steps"), 3, 1000 },
		// Each is a path's point count, allocated at once.
		{ TEXT("Paths.CreateArcPath2D"), TEXT("NumPoints"), 2, 100000 },
		{ TEXT("Paths.CreateArcPath3D"), TEXT("NumPoints"), 2, 100000 },
		{ TEXT("Paths.CreateCirclePath2D"), TEXT("NumPoints"), 2, 100000 },
		{ TEXT("Paths.CreateCirclePath3D"), TEXT("NumPoints"), 2, 100000 },
		{ TEXT("Primitives.CreateConstrainedEdgesChain"), TEXT("NumVertices"), 0, 100000 },
		{ TEXT("Primitives.CreateConstrainedEdgesLoop"), TEXT("NumVertices"), 0, 100000 },
		{ TEXT("Primitives.CreateConstrainedEdgesChain"), TEXT("Start"), -1.0e9, 1.0e9 },
		{ TEXT("Primitives.CreateConstrainedEdgesLoop"), TEXT("Start"), -1.0e9, 1.0e9 },
		// A miter's length, a multiple of the sweep's width.
		{ TEXT("Primitives.AppendSweepPolyline"), TEXT("MiterLimit"), 0, 100 },
		{ TEXT("Primitives.AppendSimpleSweptPolygon"), TEXT("MiterLimit"), 0, 100 },
		{ TEXT("Primitives.AppendSweepPolygon"), TEXT("MiterLimit"), 0, 100 },
		// A negative count is a fatal check; each cluster costs a pass over the points.
		{ TEXT("Points.KMeansClusterToIDs"), TEXT("Options.TargetNumClusters"), 0, 1000 },
		{ TEXT("Points.KMeansClusterToIDs"), TEXT("Options.MaxIterations"), 1, 1000 },
		{ TEXT("Points.DownsamplePoints"), TEXT("KeepNumPoints"), 0, MaxHeldDataItems },
		// Group IDs are kept with a margin below int32's end (GeometryScript adds 1).
		{ TEXT("BasicEdits.AddTrianglesToMesh"), TEXT("NewTriangleGroupID"), 0, 1 << 30 },
		{ TEXT("Materials.SetMaterialIDOnTriangles"), TEXT("MaterialID"), 0, MAX_int32 },
		// Stored as a float, against the per-vertex values.
		{ TEXT("Boolean.ApplyMeshIsoCurves"), TEXT("IsoValue"), -1.0e6, 1.0e6 },
	};

	/** The same, for every param of a library's ops whose name contains Param:
	 *  a primitive's step counts, which multiply into its vertex count and run
	 *  with no input mesh to bound them. (Other op cost, such as a tessellation
	 *  level or the voxel ops' grids, is not limited: the tool is local MCP.) */
	const FParamLimit GParamNameLimits[] = {
		{ TEXT("Primitives."), TEXT("Steps"), 0, 1000 },
		// Polygon offsets: round joins at 0 or fewer steps per radian use clipping's
		// hard limit, thousands of points per corner; the first match wins, so the
		// option names come before Offset.
		{ TEXT("Polygons."), TEXT("MaximumStepsPerRadian"), 1, 20 },
		{ TEXT("Polygons."), TEXT("StepsPerRadianScale"), 0, 10 },
		{ TEXT("Polygons."), TEXT("MiterLimit"), 2, 100 },
		{ TEXT("Polygons."), TEXT("Offset"), -MaxDataMagnitude, MaxDataMagnitude },
	};

	const FParamLimit* FindParamLimit(const FString& OpId, const FString& Param)
	{
		if (const FParamLimit* Limit = Algo::FindByPredicate(GParamLimits, [&OpId, &Param](const FParamLimit& L)
			{
				return OpId.Equals(L.OpId, ESearchCase::CaseSensitive) && Param.Equals(L.Param, ESearchCase::CaseSensitive);
			}))
		{
			return Limit;
		}
		return Algo::FindByPredicate(GParamNameLimits, [&OpId, &Param](const FParamLimit& L)
		{
			return OpId.StartsWith(L.OpId, ESearchCase::CaseSensitive) && Param.Contains(L.Param, ESearchCase::CaseSensitive);
		});
	}

	bool IsSelectionParam(const FProperty* P)
	{
		const FStructProperty* SP = CastField<FStructProperty>(P);
		return SP && SP->Struct == FGeometryScriptMeshSelection::StaticStruct();
	}

	/** A spatial tree the caller may pass to save the function building one
	 *  (UV transfer's SourceMeshOptionalBVH). Left empty, which builds it. */
	bool IsOptionalBvhParam(const FProperty* P)
	{
		const FStructProperty* SP = CastField<FStructProperty>(P);
		return SP && SP->Struct == FGeometryScriptDynamicMeshBVH::StaticStruct()
			&& P->GetName().Contains(TEXT("Optional"), ESearchCase::CaseSensitive);
	}

	bool TreatsEmptySelectionAsWholeMesh(const FString& OpId)
	{
		return Algo::FindByPredicate(GWholeMeshWhenSelectionEmpty, [&OpId](const TCHAR* Listed)
		{
			return OpId.Equals(Listed, ESearchCase::CaseSensitive);
		}) != nullptr;
	}

	/** An integer that names one vertex, triangle or UV element ("TriangleID",
	 *  "VertexKeep", "NewTriangle"): the function edits or reads that element,
	 *  by an id only a query could supply. Counts ("TriangleCount",
	 *  "MinNumTrianglePoints") and attribute values ("MaterialID",
	 *  "PolygroupID") are ordinary parameters. */
	bool IsElementParam(const FProperty* P)
	{
		const FStructProperty* SP = CastField<FStructProperty>(P);
		if (!P->IsA<FIntProperty>() && !(SP && SP->Struct == TBaseStructure<FIntVector>::Get()))
		{
			return false;
		}
		const FString Name = P->GetName();
		const bool bNamesElement = Name.Contains(TEXT("Vertex"), ESearchCase::CaseSensitive)
			|| Name.Contains(TEXT("Triangle"), ESearchCase::CaseSensitive)
			|| Name.Contains(TEXT("Element"), ESearchCase::CaseSensitive);
		return bNamesElement && !Name.EndsWith(TEXT("Count"), ESearchCase::CaseSensitive) && !Name.Contains(TEXT("Num"), ESearchCase::CaseSensitive)
			&& !Name.Contains(TEXT("Group"), ESearchCase::CaseSensitive);
	}

	enum class ELeaf : uint8 { None, Bool, Int, Number, Enum, String, Vector3, Vector2 };
	ELeaf ClassifyLeaf(const FProperty* P);

	UEnum* EnumOf(const FProperty* P)
	{
		if (const FEnumProperty* EP = CastField<FEnumProperty>(P))
		{
			return EP->GetEnum();
		}
		if (const FByteProperty* BP = CastField<FByteProperty>(P))
		{
			return BP->Enum;
		}
		return nullptr;
	}

	ELeaf ClassifyLeaf(const FProperty* P)
	{
		if (P->ArrayDim != 1)
		{
			return ELeaf::None;
		}
		if (P->IsA<FBoolProperty>())
		{
			return ELeaf::Bool;
		}
		if (EnumOf(P))
		{
			return ELeaf::Enum;
		}
		if (const FNumericProperty* NP = CastField<FNumericProperty>(P))
		{
			return NP->IsInteger() ? ELeaf::Int : ELeaf::Number;
		}
		if (P->IsA<FStrProperty>() || P->IsA<FNameProperty>() || P->IsA<FTextProperty>())
		{
			return ELeaf::String;
		}
		if (const FStructProperty* SP = CastField<FStructProperty>(P))
		{
			// A quaternion (an FTransform's rotation) reads and writes as a
			// rotator: pitch, yaw and roll in degrees.
			if (SP->Struct == TBaseStructure<FVector>::Get() || SP->Struct == TBaseStructure<FRotator>::Get()
				|| SP->Struct == TBaseStructure<FQuat>::Get())
			{
				return ELeaf::Vector3;
			}
			if (SP->Struct == TBaseStructure<FVector2D>::Get())
			{
				return ELeaf::Vector2;
			}
		}
		return ELeaf::None;
	}

	bool IsPlainValue(const FProperty* P, bool bInput, int32 Depth = 0);

	/** GeometryScript structs that keep their data (the list, path, polygon or
	 *  selection) in an unreflected shared pointer. Reflection sees at most
	 *  their flags, such as an index list's IndexType, so they are not plain
	 *  values: as parameters they would always be empty. */
	bool HoldsUnreflectedData(const UScriptStruct* S)
	{
		static const UScriptStruct* const Structs[] = {
			FGeometryScriptMeshSelection::StaticStruct(),
			FGeometryScriptIndexList::StaticStruct(),
			FGeometryScriptTriangleList::StaticStruct(),
			FGeometryScriptScalarList::StaticStruct(),
			FGeometryScriptVectorList::StaticStruct(),
			FGeometryScriptUVList::StaticStruct(),
			FGeometryScriptColorList::StaticStruct(),
			FGeometryScriptPolyPath::StaticStruct(),
			FGeometryScriptSimplePolygon::StaticStruct(),
			FGeometryScriptGeneralPolygonList::StaticStruct(),
			FGeometryScriptSphereCovering::StaticStruct(),
			FGeometryScriptDynamicMeshBVH::StaticStruct(),
			FGeometryScriptBakeTypeOptions::StaticStruct(),
		};
		return Algo::Find(Structs, S) != nullptr;
	}

	/** An array, map or set inside an input's option struct is left at its
	 *  default (empty) and is not a parameter. In the allowed libraries these
	 *  are per-UDIM overrides, which default to none. */
	bool IsContainer(const FProperty* P)
	{
		return P->IsA<FArrayProperty>() || P->IsA<FMapProperty>() || P->IsA<FSetProperty>();
	}

	/**
	 * A plain struct field that is not a parameter:
	 * - the IsValid of an FBox that is the function's own argument (a bounding
	 *   box primitive's), set to true by MakeDefaultBuffer: that box is the data
	 *   the op works with, and at false the op fails. Inside an option struct an
	 *   FBox's IsValid stays a parameter: there it switches the box on (the
	 *   voxel ops' custom bounds).
	 * - an empty-selection behavior, which stays FullMeshSelection (or
	 *   bProcessAllIfEmptySelection, which stays true): the op's selection is
	 *   always empty, and the other choice would make it do nothing.
	 */
	const UScriptStruct* BoxStruct()
	{
		// FBox has no TBaseStructure. Game thread (first use in GetMeshOps).
		static const UScriptStruct* const Struct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/CoreUObject.Box"));
		return Struct;
	}

	bool IsHiddenField(const FProperty* Field, bool bInArgument)
	{
		return (bInArgument && Field->GetOwnerStruct() == BoxStruct() && Field->GetFName() == TEXT("IsValid"))
			|| EnumOf(Field) == StaticEnum<EGeometryScriptEmptySelectionBehavior>()
			|| (Field->IsA<FBoolProperty>() && Field->GetFName() == TEXT("bProcessAllIfEmptySelection"));
	}

	/** A struct whose reflected fields, containers aside for an input, are all
	 *  plain values, with at least one such field. */
	bool IsPlainStruct(const UScriptStruct* S, bool bInput, int32 Depth)
	{
		if (Depth > 4 || HoldsUnreflectedData(S))
		{
			return false;
		}
		int32 Fields = 0;
		for (TFieldIterator<FProperty> It(S); It; ++It)
		{
			if (bInput && IsContainer(*It))
			{
				continue;
			}
			if (!IsPlainValue(*It, bInput, Depth + 1))
			{
				return false;
			}
			++Fields;
		}
		return Fields > 0;
	}

	bool IsPlainValue(const FProperty* P, bool bInput, int32 Depth)
	{
		if (ClassifyLeaf(P) != ELeaf::None)
		{
			return true;
		}
		const FStructProperty* SP = CastField<FStructProperty>(P);
		return SP && P->ArrayDim == 1 && IsPlainStruct(SP->Struct, bInput, Depth);
	}

	bool IsReturnParam(const FProperty* P)
	{
		return P->HasAnyPropertyFlags(CPF_ReturnParm);
	}

	/** Non-const reference parameters are outputs. Const references and by-value parameters are inputs. */
	bool IsOutParam(const FProperty* P)
	{
		return P->HasAnyPropertyFlags(CPF_OutParm) && !P->HasAnyPropertyFlags(CPF_ConstParm | CPF_ReturnParm);
	}

	const UClass* ObjectClassOf(const FProperty* P)
	{
		const FObjectPropertyBase* OP = CastField<FObjectPropertyBase>(P);
		return OP ? OP->PropertyClass : nullptr;
	}

	/** TArray<UDynamicMesh*>: a split's parts. */
	bool IsMeshArrayParam(const FProperty* P)
	{
		const FArrayProperty* AP = CastField<FArrayProperty>(P);
		const UClass* Inner = AP ? ObjectClassOf(AP->Inner) : nullptr;
		return Inner && Inner->IsChildOf(UDynamicMesh::StaticClass());
	}

	/** An array of plain leaf values, such as a split's material ID per part. Allowed only as an output. */
	bool IsLeafArray(const FProperty* P)
	{
		const FArrayProperty* AP = CastField<FArrayProperty>(P);
		return AP && ClassifyLeaf(AP->Inner) != ELeaf::None;
	}

	/** Success or Failure, which Blueprints branch on: a failure is the op's error, not a value it reports. */
	bool IsOutcomeParam(const FProperty* P)
	{
		return EnumOf(P) == StaticEnum<EGeometryScriptOutcomePins>();
	}

	TOptional<FMeshOpDesc> Analyze(UClass* Class, UFunction* Fn, const FLibrary& Library)
	{
		if (!Fn->HasAllFunctionFlags(FUNC_Static | FUNC_Native | FUNC_BlueprintCallable)
			|| Fn->HasMetaData(TEXT("DeprecatedFunction"))
			|| Fn->HasMetaData(TEXT("BlueprintInternalUseOnly")))
		{
			return {};
		}
		// _Compatibility variants are kept only for old Blueprints.
		const FString Name = Fn->GetName();
		if (Name.Contains(TEXT("_Compatibility")))
		{
			return {};
		}
		const FString Id = FString(Library.Key) + TEXT(".") + Name;
		if (Algo::FindByPredicate(GNotOffered, [&Id](const TCHAR* Listed) { return Id.Equals(Listed, ESearchCase::CaseSensitive); }))
		{
			return {};
		}

		FMeshOpDesc Desc;
		// A query reads the mesh and reports values: every function of a query
		// library, and elsewhere one named Get* (GeometryScript's name for one), one
		// Blueprints call pure (no side effects: MeshHasBoneWeights), or one that
		// takes the mesh as const (see below).
		bool bQuery = Library.bQueries || Name.StartsWith(TEXT("Get"), ESearchCase::CaseSensitive) || Fn->HasAnyFunctionFlags(FUNC_BlueprintPure);
		// Meshes GeometryScript hands back by reference (the written mesh again, as "<Name>Out").
		TArray<FProperty*> Returned;
		// Selections the function works on, in parameter order.
		TArray<FMeshOpDesc::FInput> SelectionInputs;
		// Every mesh, texture and skeleton the function takes, in parameter order.
		// One mesh is the one it edits; the rest are inputs it reads.
		TArray<FMeshOpDesc::FInput> Objects;
		// Lists the function takes, in parameter order.
		TArray<FMeshOpDesc::FInput> DataInputs;
		// Inputs Blueprints may leave unconnected (an empty list).
		TArray<FString> AutoCreated;
		Fn->GetMetaData(TEXT("AutoCreateRefTerm")).ParseIntoArray(AutoCreated, TEXT(","));
		for (FString& Param : AutoCreated)
		{
			Param.TrimStartAndEndInline();
		}
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			FProperty* P = *It;
			if (const UClass* ObjClass = ObjectClassOf(P))
			{
				if (IsReturnParam(P))
				{
					if (!ObjClass->IsChildOf(UDynamicMesh::StaticClass()))
					{
						return {};
					}
				}
				else if (ObjClass->IsChildOf(UDynamicMesh::StaticClass()))
				{
					if (IsOutParam(P) && P->HasAnyPropertyFlags(CPF_ReferenceParm))
					{
						// A mesh the function writes ("Hull Mesh"), passed in by reference.
						// It starts blank: the functions offered replace what it holds.
						Desc.Outputs.Add({ P });
					}
					else if (IsOutParam(P))
					{
						Returned.Add(P);
					}
					else
					{
						Objects.Add({ P, /*bTexture*/ false });
					}
				}
				else if (ObjClass->IsChildOf(UTexture2D::StaticClass()) && !IsOutParam(P))
				{
					Objects.Add({ P, /*bTexture*/ true });
				}
				else if (ObjClass->IsChildOf(UGeometryScriptDebug::StaticClass()))
				{
					Desc.DebugParam = P;
				}
				else if (ObjClass->IsChildOf(UDynamicMeshPool::StaticClass()) && !IsOutParam(P))
				{
					Desc.MeshPoolParam = P;
				}
				else if (ObjClass->IsChildOf(USkeleton::StaticClass()) && !IsOutParam(P))
				{
					// A skeleton asset (ComputeSmoothBoneWeights): the caller passes a mesh
					// whose bones it is made from.
					Objects.Add({ P, /*bTexture*/ false, /*bSelection*/ false, /*bOptional*/ false, /*SelectionMesh*/ nullptr, /*bSkeleton*/ true });
				}
				else
				{
					// Any other object (a component, an asset).
					return {};
				}
			}
			else if (const TOptional<FMeshDataParam> Data = ClassifyDataParam(P))
			{
				// A list: one it makes, one it takes, or (passed by reference) one it
				// edits in place or only fills, an optional input.
				const bool bRef = IsOutParam(P) && P->HasAnyPropertyFlags(CPF_ReferenceParm);
				if (IsOutParam(P) || IsReturnParam(P))
				{
					Desc.DataOutputs.Add({ P, *Data });
				}
				if (IsDataInputParam(P))
				{
					const bool bOptional = bRef || AutoCreated.Contains(P->GetName());
					DataInputs.Add({ P, /*bTexture*/ false, /*bSelection*/ false, bOptional, /*SelectionMesh*/ nullptr, /*bSkeleton*/ false, Data });
				}
			}
			else if (IsMeshArrayParam(P))
			{
				// A list of meshes the function makes (a split's parts). A list it takes
				// by reference (UPARAM(ref)) or as an input is one it reads: not offered.
				// Offered only with a part counter, which bounds what it allocates.
				if (!IsOutParam(P) || P->HasAnyPropertyFlags(CPF_ReferenceParm) || !FindPartCounter(Id))
				{
					return {};
				}
				Desc.Outputs.Add({ P, nullptr, /*bList*/ true });
				// Its meshes are new UObjects.
				Desc.bGameThread = true;
			}
			else if ((IsOutParam(P) || IsReturnParam(P)) && IsLeafArray(P))
			{
				// An array the op reports (a split's material ID per part).
				Desc.Reports.Add(P);
			}
			else if (IsOptionalBvhParam(P))
			{
				// Left empty: the function builds the tree itself.
				if (IsOutParam(P) || IsReturnParam(P))
				{
					return {};
				}
			}
			else if (IsSelectionParam(P))
			{
				if (IsReturnParam(P))
				{
					return {};
				}
				if (IsOutParam(P))
				{
					// A selection the function makes: the result of a selection
					// library op. Elsewhere it comes with an edit of the mesh, which
					// it would describe: not offered.
					if (!Library.bSelects || Desc.SelectionOutParam)
					{
						return {};
					}
					Desc.SelectionOutParam = P;
				}
				else if (!Algo::FindByPredicate(GSelectionNotOffered, [&Id](const TCHAR* Listed) { return Id.Equals(Listed, ESearchCase::CaseSensitive); }))
				{
					// A selection another call made. Optional for the functions that
					// read an empty one as the whole mesh (GWholeMeshWhenSelectionEmpty).
					SelectionInputs.Add({ P, /*bTexture*/ false, /*bSelection*/ true, /*bOptional*/ TreatsEmptySelectionAsWholeMesh(Id) });
				}
			}
			else if (!IsPlainValue(P, /*bInput*/ !IsOutParam(P) && !IsReturnParam(P)))
			{
				return {};
			}
			else if (IsElementParam(P))
			{
				// Reads or writes one vertex, triangle or element: an edit, not an operation on the mesh.
				return {};
			}
			else if (IsOutParam(P) || IsReturnParam(P))
			{
				// A value the op reports (a count, a box).
				Desc.Reports.Add(P);
			}
		}
		// A split's per-part arrays stay values, one item per part (its versions).
		if (Desc.Outputs.ContainsByPredicate([](const FMeshOpDesc::FOutput& Out) { return Out.bList; }))
		{
			for (int32 I = Desc.DataOutputs.Num() - 1; I >= 0; --I)
			{
				if (IsLeafArray(Desc.DataOutputs[I].Param))
				{
					Desc.Reports.Add(Desc.DataOutputs[I].Param);
					Desc.DataOutputs.RemoveAt(I);
				}
			}
		}
		// GeometryScript returns each written mesh again ("CopyToMeshOut"). Any
		// other mesh it hands back is one it allocates: not offered.
		for (FProperty* R : Returned)
		{
			FMeshOpDesc::FOutput* Written = Desc.Outputs.FindByPredicate([R](const FMeshOpDesc::FOutput& Out)
			{
				return !Out.bList && R->GetName() == Out.Param->GetName() + TEXT("Out");
			});
			if (!Written || Written->ReturnParam)
			{
				return {};
			}
			Written->ReturnParam = R;
		}
		// The mesh the op edits (or reads, when it writes others) is TargetMesh
		// (GeometryScript's name for it). A function with one mesh edits that one.
		// With several and none named TargetMesh, which one it edits cannot be
		// told: not offered.
		auto IsMesh = [](const FMeshOpDesc::FInput& In) { return !In.bTexture && !In.bSkeleton; };
		const FMeshOpDesc::FInput* Target = Objects.FindByPredicate([&IsMesh](const FMeshOpDesc::FInput& In)
		{
			return IsMesh(In) && In.Param->GetFName() == TEXT("TargetMesh");
		});
		const int32 Meshes = Objects.FilterByPredicate(IsMesh).Num();
		if (!Target && Meshes == 1)
		{
			Target = Objects.FindByPredicate(IsMesh);
		}
		// A selection library op that takes no mesh (combining two selections)
		// still runs on the call's mesh: the one its selections belong to.
		const bool bMeshlessSelectionOp = !Target && Meshes == 0 && Library.bSelects;
		// A function of lists and values (a circle path, a polygon union, list
		// math): it takes no mesh, and makes lists or reports values about them.
		const bool bMeshless = !Target && Meshes == 0 && !Library.bSelects && SelectionInputs.IsEmpty()
			&& (!DataInputs.IsEmpty() || !Desc.DataOutputs.IsEmpty()) && Desc.Outputs.IsEmpty() && !Desc.SelectionOutParam
			&& (!Desc.DataOutputs.IsEmpty() || Desc.Reports.ContainsByPredicate([](const FProperty* P) { return !IsOutcomeParam(P); }));
		if (!Target && !bMeshlessSelectionOp && !bMeshless)
		{
			return {};
		}
		// A selection library function that makes no selection but a list (a
		// selection's element IDs) only reads the mesh.
		bQuery |= Library.bSelects && !Desc.SelectionOutParam && !Desc.DataOutputs.IsEmpty();
		// One that takes the mesh as const cannot change it: a query.
		bQuery |= Target && Target->Param->HasAnyPropertyFlags(CPF_ConstParm);
		if (bMeshless)
		{
			bQuery = false;
		}
		else if (bQuery)
		{
			// A query that reports nothing but its outcome, or writes a mesh or a
			// selection: not offered.
			if ((!Desc.Reports.ContainsByPredicate([](const FProperty* P) { return !IsOutcomeParam(P); }) && Desc.DataOutputs.IsEmpty())
				|| !Desc.Outputs.IsEmpty() || Desc.SelectionOutParam)
			{
				return {};
			}
		}
		// A selection library function that makes no selection (a debug print), or
		// one that makes a selection and writes meshes too: not offered.
		else if (Library.bSelects != (Desc.SelectionOutParam != nullptr) || (Desc.SelectionOutParam && !Desc.Outputs.IsEmpty()))
		{
			return {};
		}
		Desc.bQuery = bQuery;
		Desc.MeshParam = Target ? Target->Param : nullptr;
		for (const FMeshOpDesc::FInput& In : Objects)
		{
			if (In.Param != Desc.MeshParam)
			{
				Desc.Inputs.Add(In);
				// Reading a texture's source data stays on the game thread.
				Desc.bGameThread |= In.bTexture;
			}
		}
		// A selection named "<X>Selection" names elements of the mesh input "<X>Mesh"
		// when there is one ("SourceSelection" of "SourceMesh"), else of the edited mesh.
		for (FMeshOpDesc::FInput& Selection : SelectionInputs)
		{
			const FString SelectionName = Selection.Param->GetName();
			const FString MeshName = SelectionName.EndsWith(TEXT("Selection"), ESearchCase::CaseSensitive) ? SelectionName.LeftChop(9) + TEXT("Mesh") : FString();
			if (const FMeshOpDesc::FInput* Mesh = Desc.Inputs.FindByPredicate([&MeshName](const FMeshOpDesc::FInput& In)
				{
					return !In.bTexture && !In.bSelection && !In.bSkeleton && In.Param->GetName().Equals(MeshName, ESearchCase::CaseSensitive);
				}))
			{
				Selection.SelectionMesh = Mesh->Param;
			}
		}
		Desc.Inputs.Append(SelectionInputs);
		Desc.Inputs.Append(DataInputs);
		Desc.bMeshless = bMeshless;

		Desc.Id = Id;
		Desc.Library = Library.Label;
		Desc.bCreatesGeometry = Library.bCreatesGeometry && !bMeshless;
		Desc.bSidecarOnly = Library.bSidecarOnlyData;
		Desc.Class = Class;
		Desc.Function = Fn;
		return Desc;
	}

	/** Change-notification plumbing, meaningless for a mesh no one is watching,
	 *  and a selection or an optional spatial tree, which stay empty. */
	bool IsHiddenParam(const FProperty* P)
	{
		return P->GetFName() == TEXT("bDeferChangeNotifications") || IsSelectionParam(P) || IsOptionalBvhParam(P);
	}

	bool IsInputParam(const FMeshOpDesc& Op, const FProperty* P)
	{
		return Op.Inputs.ContainsByPredicate([P](const FMeshOpDesc::FInput& In) { return In.Param == P; });
	}

	/** A mesh the op writes (or the pointer GeometryScript returns it through), or its mesh pool. */
	bool IsMeshOutputParam(const FMeshOpDesc& Op, const FProperty* P)
	{
		return P == Op.MeshPoolParam || Op.Outputs.ContainsByPredicate([P](const FMeshOpDesc::FOutput& Out)
		{
			return Out.Param == P || Out.ReturnParam == P;
		});
	}

	bool IsValueParam(const FMeshOpDesc& Op, const FProperty* P)
	{
		return P != Op.MeshParam && P != Op.DebugParam && !IsReturnParam(P) && !IsHiddenParam(P) && !IsInputParam(Op, P)
			&& !IsMeshOutputParam(Op, P);
	}

	/** A number as JSON: null when it is infinite or NaN, which JSON cannot carry
	 *  (UE's writer prints them as bare tokens, and the whole reply stops parsing). */
	TSharedPtr<FJsonValue> NumberJson(double Value)
	{
		return FMath::IsFinite(Value) ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNumber>(Value)) : StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>());
	}

	/** A vector as a JSON array of its components, or null when one is infinite or NaN (see NumberJson). */
	TSharedPtr<FJsonValue> VectorJson(std::initializer_list<double> Components)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const double C : Components)
		{
			if (!FMath::IsFinite(C))
			{
				return MakeShared<FJsonValueNull>();
			}
			Arr.Add(MakeShared<FJsonValueNumber>(C));
		}
		return MakeShared<FJsonValueArray>(Arr);
	}

	TSharedPtr<FJsonValue> LeafToJson(const FProperty* P, const void* Value)
	{
		switch (ClassifyLeaf(P))
		{
		case ELeaf::Bool:
			return MakeShared<FJsonValueBoolean>(CastFieldChecked<FBoolProperty>(P)->GetPropertyValue(Value));
		case ELeaf::Int:
			return MakeShared<FJsonValueNumber>(double(CastFieldChecked<FNumericProperty>(P)->GetSignedIntPropertyValue(Value)));
		case ELeaf::Number:
			return NumberJson(CastFieldChecked<FNumericProperty>(P)->GetFloatingPointPropertyValue(Value));
		case ELeaf::Enum:
		{
			const UEnum* Enum = EnumOf(P);
			int64 Raw = 0;
			if (const FEnumProperty* EP = CastField<FEnumProperty>(P))
			{
				Raw = EP->GetUnderlyingProperty()->GetSignedIntPropertyValue(Value);
			}
			else
			{
				Raw = *static_cast<const uint8*>(Value);
			}
			return MakeShared<FJsonValueString>(Enum->GetNameStringByValue(Raw));
		}
		case ELeaf::String:
		{
			FString Text;
			if (const FStrProperty* SP = CastField<FStrProperty>(P))
			{
				Text = SP->GetPropertyValue(Value);
			}
			else if (const FNameProperty* NP = CastField<FNameProperty>(P))
			{
				Text = NP->GetPropertyValue(Value).ToString();
			}
			else if (const FTextProperty* TP = CastField<FTextProperty>(P))
			{
				Text = TP->GetPropertyValue(Value).ToString();
			}
			return MakeShared<FJsonValueString>(Text);
		}
		case ELeaf::Vector3:
		{
			const UScriptStruct* S = CastFieldChecked<FStructProperty>(P)->Struct;
			if (S == TBaseStructure<FRotator>::Get() || S == TBaseStructure<FQuat>::Get())
			{
				const FRotator R = S == TBaseStructure<FQuat>::Get() ? static_cast<const FQuat*>(Value)->Rotator() : *static_cast<const FRotator*>(Value);
				return VectorJson({ R.Pitch, R.Yaw, R.Roll });
			}
			const FVector& V = *static_cast<const FVector*>(Value);
			return VectorJson({ V.X, V.Y, V.Z });
		}
		case ELeaf::Vector2:
		{
			const FVector2D& V = *static_cast<const FVector2D*>(Value);
			return VectorJson({ V.X, V.Y });
		}
		default:
			return MakeShared<FJsonValueNull>();
		}
	}

	/** A plain value (leaf, array of leaves or nested struct) as JSON, for reporting out-parameters. */
	TSharedPtr<FJsonValue> ValueToJson(const FProperty* P, const void* Value)
	{
		if (ClassifyLeaf(P) != ELeaf::None)
		{
			return LeafToJson(P, Value);
		}
		if (const FArrayProperty* AP = CastField<FArrayProperty>(P))
		{
			FScriptArrayHelper Items(AP, Value);
			TArray<TSharedPtr<FJsonValue>> Json;
			for (int32 I = 0; I < Items.Num(); ++I)
			{
				Json.Add(LeafToJson(AP->Inner, Items.GetRawPtr(I)));
			}
			return MakeShared<FJsonValueArray>(Json);
		}
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (const FStructProperty* SP = CastField<FStructProperty>(P))
		{
			for (TFieldIterator<FProperty> It(SP->Struct); It; ++It)
			{
				if (!IsContainer(*It))
				{
					Obj->SetField(It->GetName(), ValueToJson(*It, It->ContainerPtrToValuePtr<void>(Value)));
				}
			}
		}
		return MakeShared<FJsonValueObject>(Obj);
	}

	/** Whether a reported value holds a null anywhere: a number that was infinite or NaN (see NumberJson). */
	bool HoldsNull(const TSharedPtr<FJsonValue>& J)
	{
		if (!J.IsValid() || J->IsNull())
		{
			return true;
		}
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (J->TryGetArray(Items))
		{
			return Items->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Item) { return HoldsNull(Item); });
		}
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (J->TryGetObject(Obj))
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : (*Obj)->Values)
			{
				if (HoldsNull(Field.Value))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool ReadNumber(const TSharedPtr<FJsonValue>& J, double& Out)
	{
		return J.IsValid() && J->TryGetNumber(Out);
	}

	bool ReadVector(const TSharedPtr<FJsonValue>& J, int32 N, double Out[3])
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!J.IsValid() || !J->TryGetArray(Arr) || Arr->Num() != N)
		{
			return false;
		}
		for (int32 I = 0; I < N; ++I)
		{
			if (!ReadNumber((*Arr)[I], Out[I]) || !FMath::IsFinite(Out[I]))
			{
				return false;
			}
		}
		return true;
	}

	/** Integers a JSON number carries exactly (2^53). Larger ones are refused, not rounded or wrapped. */
	constexpr double MaxExactInteger = 9007199254740992.0;

	/** False when Num is outside the ClampMin/ClampMax metadata of P, the limits a
	 *  Blueprint caller gets, or outside Limit when there is one. */
	bool InClampRange(const FProperty* P, double Num, const FParamLimit* Limit, FString& OutError)
	{
		const FString Min = Limit ? FString::SanitizeFloat(Limit->Min, /*InMinFractionalDigits*/ 0) : P->GetMetaData(TEXT("ClampMin"));
		const FString Max = Limit ? FString::SanitizeFloat(Limit->Max, /*InMinFractionalDigits*/ 0) : P->GetMetaData(TEXT("ClampMax"));
		const bool bHasMin = !Min.IsEmpty() && Min.IsNumeric();
		const bool bHasMax = !Max.IsEmpty() && Max.IsNumeric();
		if ((bHasMin && Num < FCString::Atod(*Min)) || (bHasMax && Num > FCString::Atod(*Max)))
		{
			OutError = bHasMin && bHasMax ? FString::Printf(TEXT("must be from %s to %s"), *Min, *Max)
				: bHasMin ? FString::Printf(TEXT("must be at least %s"), *Min)
				: FString::Printf(TEXT("must be at most %s"), *Max);
			return false;
		}
		return true;
	}

	bool SetLeafFromJson(const FProperty* P, void* Value, const TSharedPtr<FJsonValue>& J, const FParamLimit* Limit, FString& OutError)
	{
		double Num = 0.0;
		switch (ClassifyLeaf(P))
		{
		case ELeaf::Bool:
		{
			bool B = false;
			if (!J.IsValid() || !J->TryGetBool(B))
			{
				OutError = TEXT("expected a boolean");
				return false;
			}
			CastFieldChecked<FBoolProperty>(P)->SetPropertyValue(Value, B);
			return true;
		}
		case ELeaf::Int:
			if (!ReadNumber(J, Num))
			{
				OutError = TEXT("expected an integer");
				return false;
			}
			Num = FMath::RoundToDouble(Num);
			if (!InClampRange(P, Num, Limit, OutError))
			{
				return false;
			}
			if (FMath::Abs(Num) > MaxExactInteger)
			{
				OutError = TEXT("is too large");
				return false;
			}
			{
				// Written, then read back: a value the property's type cannot hold
				// (past int32, or negative into an unsigned byte) is refused.
				const FNumericProperty* NP = CastFieldChecked<FNumericProperty>(P);
				NP->SetIntPropertyValue(Value, int64(Num));
				if (NP->GetSignedIntPropertyValue(Value) != int64(Num))
				{
					OutError = FString::Printf(TEXT("is out of range for a %s"), *P->GetCPPType());
					return false;
				}
			}
			return true;
		case ELeaf::Number:
			if (!ReadNumber(J, Num))
			{
				OutError = TEXT("expected a number");
				return false;
			}
			if (!InClampRange(P, Num, Limit, OutError))
			{
				return false;
			}
			{
				// Written, then read back: a value a float cannot hold (it would
				// become infinite, or zero) is refused.
				const FNumericProperty* NP = CastFieldChecked<FNumericProperty>(P);
				NP->SetFloatingPointPropertyValue(Value, Num);
				const double Stored = NP->GetFloatingPointPropertyValue(Value);
				if (!FMath::IsFinite(Stored) || (Stored == 0.0) != (Num == 0.0))
				{
					OutError = FString::Printf(TEXT("is out of range for a %s"), *P->GetCPPType());
					return false;
				}
			}
			return true;
		case ELeaf::Enum:
		{
			const UEnum* Enum = EnumOf(P);
			FString Name;
			int64 Raw = INDEX_NONE;
			if (J.IsValid() && J->TryGetString(Name))
			{
				Raw = Enum->GetValueByNameString(Name);
			}
			else if (ReadNumber(J, Num) && FMath::Abs(Num) <= MaxExactInteger && Enum->IsValidEnumValue(int64(Num)))
			{
				Raw = int64(Num);
			}
			// Only the entries ListMeshOps offers: not the generated _MAX, not Hidden ones.
			const int32 Index = Raw == INDEX_NONE ? INDEX_NONE : Enum->GetIndexByValue(Raw);
			if (Index == INDEX_NONE || Index >= Enum->NumEnums() - 1 || Enum->HasMetaData(TEXT("Hidden"), Index))
			{
				OutError = FString::Printf(TEXT("expected one of the %s names"), *Enum->GetName());
				return false;
			}
			if (const FEnumProperty* EP = CastField<FEnumProperty>(P))
			{
				EP->GetUnderlyingProperty()->SetIntPropertyValue(Value, Raw);
			}
			else
			{
				*static_cast<uint8*>(Value) = uint8(Raw);
			}
			return true;
		}
		case ELeaf::String:
		{
			FString S;
			if (!J.IsValid() || !J->TryGetString(S))
			{
				OutError = TEXT("expected a string");
				return false;
			}
			if (const FStrProperty* SP = CastField<FStrProperty>(P))
			{
				SP->SetPropertyValue(Value, S);
			}
			else if (const FNameProperty* NP = CastField<FNameProperty>(P))
			{
				if (S.Len() > MaxNameParamLength)
				{
					OutError = FString::Printf(TEXT("is longer than a name can be (%d characters)"), MaxNameParamLength);
					return false;
				}
				NP->SetPropertyValue(Value, FName(*S));
			}
			else
			{
				CastFieldChecked<FTextProperty>(P)->SetPropertyValue(Value, FText::FromString(S));
			}
			return true;
		}
		case ELeaf::Vector3:
		{
			double V[3];
			if (!ReadVector(J, 3, V))
			{
				OutError = TEXT("expected an array of 3 numbers");
				return false;
			}
			const UScriptStruct* S = CastFieldChecked<FStructProperty>(P)->Struct;
			if (S == TBaseStructure<FRotator>::Get())
			{
				*static_cast<FRotator*>(Value) = FRotator(V[0], V[1], V[2]);
			}
			else if (S == TBaseStructure<FQuat>::Get())
			{
				*static_cast<FQuat*>(Value) = FRotator(V[0], V[1], V[2]).Quaternion();
			}
			else
			{
				*static_cast<FVector*>(Value) = FVector(V[0], V[1], V[2]);
			}
			return true;
		}
		case ELeaf::Vector2:
		{
			double V[3];
			if (!ReadVector(J, 2, V))
			{
				OutError = TEXT("expected an array of 2 numbers");
				return false;
			}
			*static_cast<FVector2D*>(Value) = FVector2D(V[0], V[1]);
			return true;
		}
		default:
			OutError = TEXT("unsupported parameter type");
			return false;
		}
	}

	const TCHAR* LeafTypeName(ELeaf Kind)
	{
		switch (Kind)
		{
		case ELeaf::Bool: return TEXT("boolean");
		case ELeaf::Int: return TEXT("integer");
		case ELeaf::Number: return TEXT("number");
		case ELeaf::Enum: return TEXT("enum");
		case ELeaf::String: return TEXT("string");
		case ELeaf::Vector3: return TEXT("vector3");
		case ELeaf::Vector2: return TEXT("vector2");
		default: return TEXT("unknown");
		}
	}

	void SetMetaNumber(FJsonDomBuilder::FObject& Obj, const TCHAR* Key, const FProperty* P, const TCHAR* Clamp, const TCHAR* UI)
	{
		const FString& Text = P->HasMetaData(Clamp) ? P->GetMetaData(Clamp) : P->GetMetaData(UI);
		if (!Text.IsEmpty() && Text.IsNumeric())
		{
			Obj.Set(Key, FCString::Atod(*Text));
		}
	}

	/** Sets the type of leaf P on a ListMeshOps param or value entry: the type
	 *  name, a rotation's component names, an enum's names and labels. Its
	 *  description too, which for a quaternion says it goes as a rotator. */
	void SetLeafType(FJsonDomBuilder::FObject& Entry, const FProperty* P, ELeaf Kind)
	{
		Entry.Set(TEXT("type"), LeafTypeName(Kind));
		const UScriptStruct* VectorStruct = Kind == ELeaf::Vector3 ? CastFieldChecked<FStructProperty>(P)->Struct : nullptr;
		const bool bQuat = VectorStruct == TBaseStructure<FQuat>::Get();
		// A quaternion's own tooltip says it is a quaternion; it goes as a rotator here.
		const FString Tip = bQuat ? FString(TEXT("Rotation as pitch, yaw and roll, in degrees.")) : P->GetToolTipText(/*bShortTooltip*/ true).ToString();
		if (!Tip.IsEmpty() && Tip != P->GetName())
		{
			Entry.Set(TEXT("description"), Tip);
		}
		if (bQuat || VectorStruct == TBaseStructure<FRotator>::Get())
		{
			// Rotations go as pitch, yaw, roll; Unreal's details panel shows roll first.
			FJsonDomBuilder::FArray Components;
			Components.Add(TEXT("Pitch"));
			Components.Add(TEXT("Yaw"));
			Components.Add(TEXT("Roll"));
			Entry.Set(TEXT("components"), Components);
		}
		if (Kind == ELeaf::Enum)
		{
			const UEnum* Enum = EnumOf(P);
			FJsonDomBuilder::FArray Names;
			FJsonDomBuilder::FArray Labels;
			for (int32 I = 0; I < Enum->NumEnums() - 1; ++I)
			{
				if (!Enum->HasMetaData(TEXT("Hidden"), I))
				{
					Names.Add(Enum->GetNameStringByIndex(I));
					Labels.Add(Enum->GetDisplayNameTextByIndex(I).ToString());
				}
			}
			Entry.Set(TEXT("enum"), Names);
			Entry.Set(TEXT("enumLabels"), Labels);
		}
	}

	/** Appends one ListMeshOps param entry per leaf under P (recursing into structs). */
	void AddLeaves(FJsonDomBuilder::FArray& Out, const FString& OpId, const FProperty* P, const void* Value, const FString& Path,
		const FString& Group, bool bParentAdvanced = false)
	{
		const bool bAdvanced = bParentAdvanced || P->HasAnyPropertyFlags(CPF_AdvancedDisplay);
		const ELeaf Kind = ClassifyLeaf(P);
		if (Kind == ELeaf::None)
		{
			const FStructProperty* SP = CastFieldChecked<FStructProperty>(P);
			const FString SubGroup = Group.IsEmpty() ? P->GetDisplayNameText().ToString() : Group;
			for (TFieldIterator<FProperty> It(SP->Struct); It; ++It)
			{
				if (!IsContainer(*It) && !IsHiddenField(*It, /*bInArgument*/ !Path.Contains(TEXT("."))))
				{
					AddLeaves(Out, OpId, *It, It->ContainerPtrToValuePtr<void>(Value), Path + TEXT(".") + It->GetName(), SubGroup, bAdvanced);
				}
			}
			return;
		}

		if (IsPinnedParam(OpId, Path))
		{
			return;
		}
		FJsonDomBuilder::FObject Entry;
		Entry.Set(TEXT("name"), Path);
		Entry.Set(TEXT("label"), P->GetDisplayNameText().ToString());
		if (!Group.IsEmpty())
		{
			Entry.Set(TEXT("group"), Group);
		}
		SetLeafType(Entry, P, Kind);
		Entry.Set(TEXT("default"), LeafToJson(P, Value));
		if (Kind == ELeaf::Int || Kind == ELeaf::Number)
		{
			if (const FParamLimit* Limit = FindParamLimit(OpId, Path))
			{
				Entry.Set(TEXT("min"), Limit->Min);
				Entry.Set(TEXT("max"), Limit->Max);
			}
			else
			{
				SetMetaNumber(Entry, TEXT("min"), P, TEXT("ClampMin"), TEXT("UIMin"));
				SetMetaNumber(Entry, TEXT("max"), P, TEXT("ClampMax"), TEXT("UIMax"));
			}
		}
		if (P->HasMetaData(TEXT("EditCondition")))
		{
			Entry.Set(TEXT("editCondition"), P->GetMetaData(TEXT("EditCondition")));
		}
		if (bAdvanced)
		{
			Entry.Set(TEXT("advanced"), true);
		}
		Out.Add(Entry);
	}

	/** What a value the op reports is called: its display name, or for a returned
	 *  value, the function's less "Get" ("Has Material IDs"), which says more than
	 *  the returned value's own display name ("Enabled"). */
	FString ReportLabel(const FMeshOpDesc& Op, const FProperty* P)
	{
		if (!IsReturnParam(P))
		{
			return P->GetDisplayNameText().ToString();
		}
		FString Label = Op.Function->GetDisplayNameText().ToString();
		Label.RemoveFromStart(TEXT("Get "), ESearchCase::CaseSensitive);
		return Label;
	}

	/** Appends one ListMeshOps value entry per leaf under P, a value an op reports
	 *  (recursing into structs). An array of leaves is one entry, a list. */
	void AddValueLeaves(FJsonDomBuilder::FArray& Out, const FProperty* P, const FString& Path, const FString& Label, const FString& Group)
	{
		const FArrayProperty* AP = CastField<FArrayProperty>(P);
		const FProperty* Leaf = AP ? AP->Inner : P;
		const ELeaf Kind = ClassifyLeaf(Leaf);
		if (Kind == ELeaf::None)
		{
			const FStructProperty* SP = CastFieldChecked<FStructProperty>(P);
			for (TFieldIterator<FProperty> It(SP->Struct); It; ++It)
			{
				// Left out of the reported value too (see ValueToJson).
				if (!IsContainer(*It))
				{
					AddValueLeaves(Out, *It, Path + TEXT(".") + It->GetName(), It->GetDisplayNameText().ToString(), Group.IsEmpty() ? Label : Group);
				}
			}
			return;
		}
		FJsonDomBuilder::FObject Entry;
		Entry.Set(TEXT("name"), Path);
		Entry.Set(TEXT("label"), Label);
		if (!Group.IsEmpty())
		{
			Entry.Set(TEXT("group"), Group);
		}
		SetLeafType(Entry, Leaf, Kind);
		if (AP)
		{
			Entry.Set(TEXT("list"), true);
		}
		Out.Add(Entry);
	}

	/**
	 * Resolves "Param.Field.Field" to a leaf property and its value address in
	 * Buffer. The path must be the name ListMeshOps lists, exactly: same case,
	 * no empty parts. Lookups by name (GParamLimits) then see the same text the
	 * property was found by.
	 */
	const FProperty* ResolvePath(const FMeshOpDesc& Op, uint8* Buffer, const FString& Path, void*& OutValue)
	{
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("."), /*bCullEmpty*/ false);
		if (Parts.IsEmpty() || Parts.Contains(FString()))
		{
			return nullptr;
		}
		const FProperty* Prop = nullptr;
		for (TFieldIterator<FProperty> It(Op.Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (It->GetName().Equals(Parts[0], ESearchCase::CaseSensitive) && IsValueParam(Op, *It) && !IsOutParam(*It))
			{
				Prop = *It;
				break;
			}
		}
		if (!Prop)
		{
			return nullptr;
		}
		void* Value = Prop->ContainerPtrToValuePtr<void>(Buffer);
		for (int32 I = 1; I < Parts.Num(); ++I)
		{
			// A leaf is set whole: "Transform.Rotation.W" would write one raw
			// quaternion component.
			if (ClassifyLeaf(Prop) != ELeaf::None)
			{
				return nullptr;
			}
			const FStructProperty* SP = CastField<FStructProperty>(Prop);
			// An FName of NAME_SIZE characters or more is a fatal check, so a
			// longer part cannot name a field anyway: refuse it before the lookup.
			const FProperty* Field = SP && Parts[I].Len() < NAME_SIZE ? SP->Struct->FindPropertyByName(FName(*Parts[I])) : nullptr;
			// FName lookups ignore case; the path must not.
			if (!Field || !Field->GetName().Equals(Parts[I], ESearchCase::CaseSensitive)
				|| IsContainer(Field) || IsHiddenField(Field, /*bInArgument*/ I == 1))
			{
				return nullptr;
			}
			Value = Field->ContainerPtrToValuePtr<void>(Value);
			Prop = Field;
		}
		OutValue = Value;
		return ClassifyLeaf(Prop) != ELeaf::None && !IsPinnedParam(Op.Id, Path) ? Prop : nullptr;
	}

	/** Parameter buffer for Fn with every parameter constructed and the C++ defaults applied. */
	uint8* MakeDefaultBuffer(const UFunction* Fn)
	{
		uint8* Buffer = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Fn->ParmsSize, 1), Fn->GetMinAlignment()));
		FMemory::Memzero(Buffer, Fn->ParmsSize);
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Buffer);
#if WITH_EDITORONLY_DATA
			// UHT records C++ default arguments as metadata. Vectors and rotators
			// are written there as "X,Y,Z", which ImportText does not read. Other
			// struct parameters keep their USTRUCT defaults.
			const FString Default = Fn->GetMetaData(*(TEXT("CPP_Default_") + It->GetName()));
			if (!Default.IsEmpty())
			{
				void* Value = It->ContainerPtrToValuePtr<void>(Buffer);
				const FStructProperty* SP = CastField<FStructProperty>(*It);
				if (!SP)
				{
					It->ImportText_Direct(*Default, Value, nullptr, PPF_None);
				}
				else if (SP->Struct == TBaseStructure<FVector>::Get())
				{
					FDefaultValueHelper::ParseVector(Default, *static_cast<FVector*>(Value));
				}
				else if (SP->Struct == TBaseStructure<FRotator>::Get())
				{
					FDefaultValueHelper::ParseRotator(Default, *static_cast<FRotator*>(Value));
				}
				else if (SP->Struct == TBaseStructure<FVector2D>::Get())
				{
					FDefaultValueHelper::ParseVector2D(Default, *static_cast<FVector2D*>(Value));
				}
			}
#endif
			// A box the function takes as its argument is valid (see IsHiddenField).
			if (const FStructProperty* SP = CastField<FStructProperty>(*It); SP && SP->ArrayDim == 1 && SP->Struct == BoxStruct())
			{
				SP->ContainerPtrToValuePtr<FBox>(Buffer)->IsValid = true;
			}
		}
		return Buffer;
	}

	void FreeBuffer(const UFunction* Fn, uint8* Buffer)
	{
		if (!Buffer)
		{
			return;
		}
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(Buffer);
		}
		FMemory::Free(Buffer);
	}

	/** A param named exactly UVChannel, UVSetIndex or TargetUVChannel: a channel of
	 *  the edited mesh, created before the op if missing. Not SourceUVChannel and
	 *  the like, which name a channel of an input mesh. */
	bool IsUVChannelParam(const FProperty* P)
	{
		return P->IsA<FIntProperty>()
			&& (P->GetFName() == TEXT("UVChannel") || P->GetFName() == TEXT("UVSetIndex") || P->GetFName() == TEXT("TargetUVChannel"));
	}
}

const TArray<FMeshOpDesc>& GetMeshOps()
{
	check(IsInGameThread());
	static TArray<FMeshOpDesc> Ops;
	static bool bBuilt = false;
	if (!bBuilt)
	{
		bBuilt = true;
		for (const FLibrary& Lib : GLibraries)
		{
			UClass* Class = FindObject<UClass>(nullptr, Lib.ClassPath);
			if (!Class)
			{
				continue;
			}
			for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
			{
				if (TOptional<FMeshOpDesc> Desc = Analyze(Class, *It, Lib))
				{
					Ops.Add(MoveTemp(*Desc));
				}
			}
		}
		Ops.Sort([](const FMeshOpDesc& A, const FMeshOpDesc& B) { return A.Id < B.Id; });
	}
	return Ops;
}

const FMeshOpDesc* FindMeshOp(const FString& Id)
{
	return GetMeshOps().FindByPredicate([&Id](const FMeshOpDesc& Op) { return Op.Id == Id; });
}

FJsonDomBuilder::FObject DescribeMeshOp(const FMeshOpDesc& Op)
{
	FJsonDomBuilder::FObject Obj;
	Obj.Set(TEXT("id"), Op.Id);
	Obj.Set(TEXT("library"), Op.Library);
	if (Op.bCreatesGeometry)
	{
		Obj.Set(TEXT("createsGeometry"), true);
	}
	if (Op.bSidecarOnly)
	{
		Obj.Set(TEXT("sidecarOnly"), true);
	}
	if (Op.bMeshless)
	{
		Obj.Set(TEXT("meshless"), true);
	}
	if (Op.Inputs.Num() > 0)
	{
		FJsonDomBuilder::FArray Inputs;
		for (const FMeshOpDesc::FInput& In : Op.Inputs)
		{
			FJsonDomBuilder::FObject Entry;
			Entry.Set(TEXT("name"), In.Param->GetName());
			Entry.Set(TEXT("label"), In.Param->GetDisplayNameText().ToString());
			Entry.Set(TEXT("type"), In.Data ? TEXT("data") : In.bSelection ? TEXT("selection") : In.bTexture ? TEXT("image") : In.bSkeleton ? TEXT("skeleton") : TEXT("mesh"));
			if (In.Data)
			{
				Entry.Set(TEXT("kind"), DataKindName(In.Data->Kind));
				// A PolyPath carries whether its ends join (inline items' `closed`).
				if (In.Data->Container == EMeshDataContainer::PolyPath)
				{
					Entry.Set(TEXT("path"), true);
				}
			}
			if (In.bOptional)
			{
				Entry.Set(TEXT("optional"), true);
			}
			if (In.SelectionMesh)
			{
				// The mesh input whose elements the selection names; else the edited mesh.
				Entry.Set(TEXT("of"), In.SelectionMesh->GetName());
			}
			Inputs.Add(Entry);
		}
		Obj.Set(TEXT("inputs"), Inputs);
	}
	if (Op.SelectionOutParam)
	{
		FJsonDomBuilder::FObject Selects;
		Selects.Set(TEXT("name"), Op.SelectionOutParam->GetName());
		Selects.Set(TEXT("label"), Op.SelectionOutParam->GetDisplayNameText().ToString());
		Obj.Set(TEXT("selects"), Selects);
	}
	if (Op.Outputs.Num() > 0)
	{
		FJsonDomBuilder::FArray Writes;
		for (const FMeshOpDesc::FOutput& Out : Op.Outputs)
		{
			FJsonDomBuilder::FObject Entry;
			Entry.Set(TEXT("name"), Out.Param->GetName());
			Entry.Set(TEXT("label"), Out.Param->GetDisplayNameText().ToString());
			if (Out.bList)
			{
				Entry.Set(TEXT("list"), true);
			}
			Writes.Add(Entry);
		}
		Obj.Set(TEXT("writes"), Writes);
	}
	Obj.Set(TEXT("function"), Op.Function->GetName());
	Obj.Set(TEXT("label"), Op.Function->GetDisplayNameText().ToString());
	const FString Tip = Op.Function->GetToolTipText(/*bShortTooltip*/ true).ToString();
	if (!Tip.IsEmpty())
	{
		Obj.Set(TEXT("description"), Tip);
	}

	uint8* Defaults = MakeDefaultBuffer(Op.Function);
	FJsonDomBuilder::FArray Params;
	for (TFieldIterator<FProperty> It(Op.Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		if (IsValueParam(Op, *It) && !IsOutParam(*It))
		{
			AddLeaves(Params, Op.Id, *It, It->ContainerPtrToValuePtr<void>(Defaults), It->GetName(), FString());
		}
	}
	FreeBuffer(Op.Function, Defaults);
	Obj.Set(TEXT("params"), Params);

	// 'outputs' names every value the op reports, as RunMeshOps returns them;
	// 'values' types each leaf of them, by dotted name, as params are.
	FJsonDomBuilder::FArray Outputs;
	FJsonDomBuilder::FArray Values;
	for (const FProperty* Report : Op.Reports)
	{
		Outputs.Add(Report->GetName());
		if (!IsOutcomeParam(Report))
		{
			AddValueLeaves(Values, Report, Report->GetName(), ReportLabel(Op, Report), FString());
		}
	}
	if (Outputs.Num() > 0)
	{
		Obj.Set(TEXT("outputs"), Outputs);
	}
	if (Values.Num() > 0)
	{
		Obj.Set(TEXT("values"), Values);
	}
	if (Op.DataOutputs.Num() > 0)
	{
		FJsonDomBuilder::FArray Data;
		for (const FMeshOpDesc::FDataOutput& Out : Op.DataOutputs)
		{
			FJsonDomBuilder::FObject Entry;
			Entry.Set(TEXT("name"), Out.Param->GetName());
			Entry.Set(TEXT("label"), ReportLabel(Op, Out.Param));
			Entry.Set(TEXT("kind"), DataKindName(Out.Type.Kind));
			Data.Add(Entry);
		}
		Obj.Set(TEXT("data"), Data);
	}
	if (Op.bQuery)
	{
		Obj.Set(TEXT("query"), true);
	}
	return Obj;
}

FBoundMeshOp::FBoundMeshOp(const FMeshOpDesc& InOp)
	: Op(&InOp)
	, Buffer(MakeDefaultBuffer(InOp.Function))
{
}

TOptional<int32> FBoundMeshOp::GetIntArg(FName Param) const
{
	for (TFieldIterator<FProperty> It(Op->Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		if (It->GetFName() == Param && It->IsA<FIntProperty>() && !IsOutParam(*It))
		{
			return CastFieldChecked<FIntProperty>(*It)->GetPropertyValue_InContainer(Buffer);
		}
	}
	return {};
}

FBoundMeshOp::~FBoundMeshOp()
{
	FreeBuffer(Op->Function, Buffer);
}

TUniquePtr<FBoundMeshOp> FBoundMeshOp::Bind(const FMeshOpDesc& Op, const TSharedPtr<FJsonObject>& Args, FString& OutError)
{
	TUniquePtr<FBoundMeshOp> Bound(new FBoundMeshOp(Op));
	if (Args.IsValid())
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Arg : Args->Values)
		{
			const FString Name(Arg.Key);
			void* Value = nullptr;
			const FProperty* Leaf = ResolvePath(Op, Bound->Buffer, Name, Value);
			if (!Leaf)
			{
				OutError = FString::Printf(TEXT("%s has no parameter '%s'."), *Op.Id, *Name);
				return nullptr;
			}
			FString Why;
			if (!SetLeafFromJson(Leaf, Value, Arg.Value, FindParamLimit(Op.Id, Name), Why))
			{
				OutError = FString::Printf(TEXT("%s parameter '%s': %s."), *Op.Id, *Name, *Why);
				return nullptr;
			}
		}
	}

	// A UV channel index (UVSetIndex, UVLayer, SourceUVChannel, ...) or count
	// (NumUVSets) out of range is refused: GeometryScript does not check every
	// one, and a negative index can crash it. Only the edited mesh's channel
	// params (IsUVChannelParam) also say which channels to create first, or to
	// require for an op that writes other meshes (see Invoke); SourceUVChannel
	// names a channel of an input mesh.
	// A meshless op has no UV channels: its UV ints name list components (UVComponent).
	for (TFieldIterator<FProperty> It(Op.Function); It && It->HasAnyPropertyFlags(CPF_Parm) && !Op.bMeshless; ++It)
	{
		if (IsOutParam(*It) || !It->IsA<FIntProperty>() || !It->GetName().Contains(TEXT("UV"), ESearchCase::CaseSensitive))
		{
			continue;
		}
		const int32 Value = CastFieldChecked<FIntProperty>(*It)->GetPropertyValue_InContainer(Bound->Buffer);
		const int32 Max = It->GetName().StartsWith(TEXT("Num"), ESearchCase::CaseSensitive) ? MAX_STATIC_TEXCOORDS : MAX_STATIC_TEXCOORDS - 1;
		if (Value < 0 || Value > Max)
		{
			OutError = FString::Printf(TEXT("%s parameter '%s': a mesh has at most %d UV channels, so it must be from 0 to %d."),
				*Op.Id, *It->GetName(), MAX_STATIC_TEXCOORDS, Max);
			return nullptr;
		}
		// A query checks its channel itself and reports whether it exists.
		if (IsUVChannelParam(*It) && !Op.bQuery)
		{
			Bound->UVChannels.AddUnique(Value);
		}
	}
	return Bound;
}

bool FBoundMeshOp::Invoke(UDynamicMesh* Mesh, const TMap<FName, UObject*>& Inputs, const TArray<UDynamicMesh*>& Blanks,
	UGeometryScriptDebug* Debug, TArray<UDynamicMesh*>& OutWritten, FGeometryScriptMeshSelection* OutSelection,
	FJsonDomBuilder::FObject& OutOutputs, TArray<TPair<FName, FMeshDataValue>>& OutData, TArray<FString>& OutWarnings, FString& OutError)
{
	// A selection the caller passes that is empty selects nothing. The functions
	// with an optional selection read an empty one as the whole mesh (a hidden
	// setting), so an op given an empty selection does not run: an edit leaves
	// the mesh as it was, and an op whose result is something else has nothing
	// to make it from.
	for (const FMeshOpDesc::FInput& In : Op->Inputs)
	{
		UObject* const* Object = In.bSelection && In.bOptional ? Inputs.Find(In.Param->GetFName()) : nullptr;
		const UUnrealCanvasMeshSelection* Held = Object ? Cast<UUnrealCanvasMeshSelection>(*Object) : nullptr;
		if (Held && Held->Selection.IsEmpty())
		{
			if (Op->ReadsOnly())
			{
				OutError = FString::Printf(TEXT("%s: the %s selection is empty."), *Op->Id, *In.Param->GetName());
				return false;
			}
			OutWarnings.Add(FString::Printf(TEXT("The %s selection is empty, so %s left the mesh as it was."), *In.Param->GetName(), *Op->Id));
			return true;
		}
	}

	// GeometryScript UV functions refuse a channel the mesh does not have yet.
	// Writing to a new channel (lightmap UVs in channel 1) is a normal request,
	// so create the missing layers first. An op that only edits existing UVs
	// leaves a created channel empty; that is reported after it runs.
	int32 UVLayersBefore = 0;
	const int32 RequiredUVChannels = UVChannels.IsEmpty() ? 0 : FMath::Max(UVChannels) + 1;
	if (RequiredUVChannels > 0 && Op->ReadsOnly())
	{
		// An op whose result is not this mesh only reads it, so its channel must
		// exist already (CopyMeshUVLayerToMesh dereferences a null attribute set
		// when it does not).
		Mesh->ProcessMesh([&UVLayersBefore](const UE::Geometry::FDynamicMesh3& M)
		{
			UVLayersBefore = M.HasAttributes() ? M.Attributes()->NumUVLayers() : 0;
		});
		if (UVLayersBefore < RequiredUVChannels)
		{
			OutError = FString::Printf(TEXT("%s reads UV channel %d, and the mesh has %d."), *Op->Id, RequiredUVChannels - 1, UVLayersBefore);
			return false;
		}
	}
	else if (RequiredUVChannels > 0)
	{
		Mesh->EditMesh([RequiredUVChannels, &UVLayersBefore](UE::Geometry::FDynamicMesh3& EditMesh)
		{
			EditMesh.EnableAttributes();
			UVLayersBefore = EditMesh.Attributes()->NumUVLayers();
			if (UVLayersBefore < RequiredUVChannels)
			{
				EditMesh.Attributes()->SetNumUVLayers(RequiredUVChannels);
			}
		});
	}

	// A PolyGroup layer an op only reads must exist: GeometryScript's const
	// queries index the mesh's extended layers without a range check (a fatal
	// check). An op that edits the mesh checks the layer itself.
	if (Op->ReadsOnly())
	{
		int32 Layers = 0;
		Mesh->ProcessMesh([&Layers](const UE::Geometry::FDynamicMesh3& M)
		{
			Layers = M.HasAttributes() ? M.Attributes()->NumPolygroupLayers() : 0;
		});
		for (TFieldIterator<FProperty> It(Op->Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const FStructProperty* SP = CastField<FStructProperty>(*It);
			if (!SP || SP->Struct != FGeometryScriptGroupLayer::StaticStruct() || IsOutParam(*It))
			{
				continue;
			}
			const FGeometryScriptGroupLayer& Layer = *SP->ContainerPtrToValuePtr<FGeometryScriptGroupLayer>(Buffer);
			if (!Layer.bDefaultLayer && (Layer.ExtendedLayerIndex < 0 || Layer.ExtendedLayerIndex >= Layers))
			{
				OutError = FString::Printf(TEXT("%s reads PolyGroup layer %d, and the mesh has %d."), *Op->Id, Layer.ExtendedLayerIndex, Layers);
				return false;
			}
		}
	}

	if (Op->MeshParam)
	{
		CastFieldChecked<FObjectPropertyBase>(Op->MeshParam)->SetObjectPropertyValue_InContainer(Buffer, Mesh);
	}
	// Every list param, input or not, gets its own new storage: GeometryScript
	// dereferences a list's storage unchecked in places, and writes through a
	// shared one.
	for (const FMeshOpDesc::FDataOutput& Out : Op->DataOutputs)
	{
		FMeshDataValue Empty;
		Empty.Kind = Out.Type.Kind;
		WriteDataParam(Out.Type, Empty, Out.Param->ContainerPtrToValuePtr<void>(Buffer));
	}
	for (const FMeshOpDesc::FInput& In : Op->Inputs)
	{
		UObject* const* Object = Inputs.Find(In.Param->GetFName());
		if (In.Data)
		{
			const UUnrealCanvasMeshData* Data = Object ? Cast<UUnrealCanvasMeshData>(*Object) : nullptr;
			if (!Data && !In.bOptional)
			{
				OutError = FString::Printf(TEXT("%s has no %s list."), *Op->Id, *In.Param->GetName());
				return false;
			}
			FMeshDataValue Empty;
			Empty.Kind = In.Data->Kind;
			const FMeshDataValue& Value = Data ? Data->Value : Empty;
			FString Why;
			if (Value.Kind != In.Data->Kind)
			{
				OutError = FString::Printf(TEXT("%s: its %s input takes a %s list, and was given a %s list."), *Op->Id, *In.Param->GetName(),
					DataKindName(In.Data->Kind), DataKindName(Value.Kind));
				return false;
			}
			if (!CheckDataValue(Value, Why))
			{
				OutError = FString::Printf(TEXT("%s: the %s list %s"), *Op->Id, *In.Param->GetName(), *Why);
				return false;
			}
			WriteDataParam(*In.Data, Value, In.Param->ContainerPtrToValuePtr<void>(Buffer));
			continue;
		}
		if (!Object || !*Object)
		{
			if (In.bOptional)
			{
				// Left empty: the whole mesh.
				continue;
			}
			OutError = FString::Printf(TEXT("%s has no %s input."), *Op->Id, *In.Param->GetName());
			return false;
		}
		if (In.bSelection)
		{
			// A struct copy shares the selection's storage; GeometryScript copies
			// before it changes one.
			const UUnrealCanvasMeshSelection* Held = Cast<UUnrealCanvasMeshSelection>(*Object);
			if (!Held)
			{
				OutError = FString::Printf(TEXT("%s: its %s input is not a selection."), *Op->Id, *In.Param->GetName());
				return false;
			}
			*CastFieldChecked<FStructProperty>(In.Param)->ContainerPtrToValuePtr<FGeometryScriptMeshSelection>(Buffer) = Held->Selection;
			continue;
		}
		const FObjectPropertyBase* ObjectParam = CastFieldChecked<FObjectPropertyBase>(In.Param);
		if (!(*Object)->IsA(ObjectParam->PropertyClass))
		{
			OutError = FString::Printf(TEXT("%s: its %s input is not a %s."), *Op->Id, *In.Param->GetName(), *ObjectParam->PropertyClass->GetName());
			return false;
		}
		ObjectParam->SetObjectPropertyValue_InContainer(Buffer, *Object);
	}
	int32 Blank = 0;
	for (const FMeshOpDesc::FOutput& Out : Op->Outputs)
	{
		if (!Out.bList)
		{
			if (!Blanks.IsValidIndex(Blank) || !Blanks[Blank])
			{
				OutError = FString::Printf(TEXT("%s has no mesh to write its %s into."), *Op->Id, *Out.Param->GetName());
				return false;
			}
			CastFieldChecked<FObjectPropertyBase>(Out.Param)->SetObjectPropertyValue_InContainer(Buffer, Blanks[Blank++]);
		}
	}
	if (Op->DebugParam)
	{
		CastFieldChecked<FObjectPropertyBase>(Op->DebugParam)->SetObjectPropertyValue_InContainer(Buffer, Debug);
	}
	// A split makes a UObject per part: refuse one that would make too many before it does.
	if (const FPartCounter* Counter = FindPartCounter(Op->Id))
	{
		int32 Parts = 0;
		Mesh->ProcessMesh([this, Counter, &Parts](const UE::Geometry::FDynamicMesh3& M) { Parts = Counter->Count(M, Op->Function, Buffer); });
		if (Parts > MaxWrittenMeshes)
		{
			OutError = FString::Printf(TEXT("%s would make %d meshes; at most %d."), *Op->Id, Parts, MaxWrittenMeshes);
			return false;
		}
	}
	if (const FRunCheck* RunCheck = FindRunCheck(Op->Id))
	{
		FString Why;
		Mesh->ProcessMesh([this, RunCheck, &Why](const UE::Geometry::FDynamicMesh3& M) { Why = RunCheck->Check(M, Op->Function, Buffer); });
		if (!Why.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s: %s"), *Op->Id, *Why);
			return false;
		}
	}
	const int32 MessagesBefore = Debug ? Debug->Messages.Num() : 0;
	// No GC lock: holding it through a long op would make any garbage collection
	// the editor forces meanwhile stall the game thread until the op ends. The op
	// only touches objects the caller keeps reachable, and the allowlisted
	// libraries create, load and change no UObjects (but for a list output's
	// meshes: those ops run on the game thread, see bGameThread). ProcessEvent's
	// !IsUnreachable() check holds during a concurrent GC too: marking flips the
	// MaybeUnreachable flag, and Unreachable is set only on objects still
	// unmarked when it ends (GatherUnreachableObjects), never on reachable ones.
	Op->Class->GetDefaultObject()->ProcessEvent(Op->Function, Buffer);

	bool bFailed = false;
	for (const FProperty* Report : Op->Reports)
	{
		TSharedPtr<FJsonValue> Value = ValueToJson(Report, Report->ContainerPtrToValuePtr<void>(Buffer));
		if (IsOutcomeParam(Report) && Value->AsString() == TEXT("Failure"))
		{
			bFailed = true;
		}
		if (HoldsNull(Value))
		{
			OutWarnings.Add(FString::Printf(TEXT("%s reported %s as infinite or not a number, which is null here."), *Op->Id, *Report->GetName()));
		}
		OutOutputs.Set(Report->GetName(), Value);
	}

	TArray<FString> Errors;
	if (Debug)
	{
		for (int32 I = MessagesBefore; I < Debug->Messages.Num(); ++I)
		{
			const FGeometryScriptDebugMessage& Msg = Debug->Messages[I];
			(Msg.MessageType == EGeometryScriptDebugMessageType::ErrorMessage ? Errors : OutWarnings).Add(Msg.Message.ToString());
		}
	}
	if (Errors.Num() > 0 || bFailed)
	{
		OutError = Errors.Num() > 0 ? FString::Join(Errors, TEXT(" ")) : FString::Printf(TEXT("%s reported failure."), *Op->Id);
		return false;
	}
	if (Op->SelectionOutParam && OutSelection)
	{
		*OutSelection = *CastFieldChecked<FStructProperty>(Op->SelectionOutParam)->ContainerPtrToValuePtr<FGeometryScriptMeshSelection>(Buffer);
	}
	for (const FMeshOpDesc::FDataOutput& Out : Op->DataOutputs)
	{
		FMeshDataValue Value;
		ReadDataParam(Out.Type, Out.Param->ContainerPtrToValuePtr<void>(Buffer), Value);
		if (Value.NumPoints() > MaxHeldDataItems)
		{
			OutError = FString::Printf(TEXT("%s made a %s list of %lld items; a list holds at most %d."), *Op->Id, *Out.Param->GetName(),
				Value.NumPoints(), MaxHeldDataItems);
			return false;
		}
		OutData.Emplace(Out.Param->GetFName(), MoveTemp(Value));
	}
	Blank = 0;
	for (const FMeshOpDesc::FOutput& Out : Op->Outputs)
	{
		if (!Out.bList)
		{
			OutWritten.Add(Blanks[Blank++]);
			continue;
		}
		const FArrayProperty* AP = CastFieldChecked<FArrayProperty>(Out.Param);
		const FObjectPropertyBase* Inner = CastFieldChecked<FObjectPropertyBase>(AP->Inner);
		FScriptArrayHelper Parts(AP, AP->ContainerPtrToValuePtr<void>(Buffer));
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			if (UDynamicMesh* Part = Cast<UDynamicMesh>(Inner->GetObjectPropertyValue(Parts.GetRawPtr(I))))
			{
				OutWritten.Add(Part);
			}
		}
	}
	for (const int32 Channel : UVChannels)
	{
		if (Channel < UVLayersBefore)
		{
			continue;
		}
		bool bEmpty = false;
		Mesh->ProcessMesh([Channel, &bEmpty](const UE::Geometry::FDynamicMesh3& M)
		{
			bEmpty = M.HasAttributes() && Channel < M.Attributes()->NumUVLayers()
				&& M.Attributes()->GetUVLayer(Channel)->ElementCount() == 0;
		});
		if (bEmpty)
		{
			OutError = FString::Printf(TEXT("UV channel %d does not exist on the mesh, which has %d."), Channel, UVLayersBefore);
			return false;
		}
	}
	return true;
}
}
