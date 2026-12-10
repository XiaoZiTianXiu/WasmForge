// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Curve/GeneralPolygon2.h"
#include "Dom/JsonValue.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "JsonDomBuilder.h"
#include "UObject/Object.h"

#include "UnrealCanvasMeshData.generated.h"

class FProperty;

/** What a list a mesh op takes or makes holds, one element type per kind. */
UENUM()
enum class EUnrealCanvasMeshDataKind : uint8
{
	Vector2,
	Vector3,
	Transform,
	Index,
	Scalar,
	Color,
	Triangle,
	Pair,
	Polygons,
};

namespace UE::UnrealCanvasBridge::MeshOps
{
	/**
	 * A list's items, outside any UObject: what an op reads or writes. Only the
	 * array of its kind is used. GeometryScript keeps list data unreflected, in
	 * shared storage, so a list is copied into this and out of it, never shared.
	 */
	struct FMeshDataValue
	{
		EUnrealCanvasMeshDataKind Kind = EUnrealCanvasMeshDataKind::Vector2;
		TArray<FVector2D> Vector2s;
		TArray<FVector> Vector3s;
		TArray<FTransform> Transforms;
		TArray<int32> Indices;
		TArray<double> Scalars;
		TArray<FLinearColor> Colors;
		TArray<FIntVector> Triangles;
		TArray<FIntPoint> Pairs;
		TArray<UE::Geometry::FGeneralPolygon2d> Polygons;
		/** A path's ends join (a PolyPath's bClosedLoop). Vector2 and Vector3 only. */
		bool bClosed = false;
		/** What an index list's integers name (GeometryScript's IndexType). */
		EGeometryScriptIndexType IndexType = EGeometryScriptIndexType::Any;

		/** Items in the list: points, transforms, numbers, polygons. */
		int32 Num() const;
		/** Points of every polygon's outline and holes, for a Polygons list; else Num(). */
		int64 NumPoints() const;
	};
}

/**
 * A list a mesh op made (RunMeshOps): points, a path, polygons, per-vertex
 * values. Kept in the editor so a later call can use it, as a selection is:
 * GeometryScript list data cannot be serialized, so calls pass this object's
 * path. One subclass per kind, so a client can tell kinds apart by class.
 */
UCLASS(Transient, Abstract)
class UUnrealCanvasMeshData : public UObject
{
	GENERATED_BODY()

public:
	UE::UnrealCanvasBridge::MeshOps::FMeshDataValue Value;

	/** Hash of the kind, flags and items: the list's identity for caches. */
	FString ContentHash;

	/** SHA-256 of the .glb of the mesh it was read from, when an op read one. */
	FString MeshHash;
};

UCLASS(Transient)
class UUnrealCanvasVector2List : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasVector3List : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasTransformList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasIndexList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasScalarList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasColorList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasTriangleList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasPairList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUnrealCanvasPolygonList : public UUnrealCanvasMeshData
{
	GENERATED_BODY()
};

namespace UE::UnrealCanvasBridge::MeshOps
{
	/** Most items an inline list may hold (for Polygons, points over all outlines and holes). */
	inline constexpr int32 MaxDataItems = 100000;

	/** Most items a list an op makes may hold (a mesh's vertex positions). */
	inline constexpr int32 MaxHeldDataItems = 4 * 1024 * 1024;

	/** Most items a reply lists for a list an op made; a longer one gives only its count. */
	inline constexpr int32 MaxReplyItems = 64;

	/** Largest coordinate or number an op takes in a list. GeometryScript's
	 *  triangulators, polygon clipping and float attributes break down on
	 *  larger, infinite or NaN values. */
	inline constexpr double MaxDataMagnitude = 1.0e7;

	/** How a parameter holds a list: a plain array, or one of GeometryScript's list structs. */
	enum class EMeshDataContainer : uint8
	{
		Vector2Array,
		Vector3Array,
		TransformArray,
		IntArray,
		DoubleArray,
		FloatArray,
		ColorArray,
		IntVectorArray,
		IntPointArray,
		IndexList,
		TriangleList,
		ScalarList,
		VectorList,
		UVList,
		ColorList,
		PolyPath,
		SimplePolygon,
		PolygonList,
	};

	struct FMeshDataParam
	{
		EUnrealCanvasMeshDataKind Kind = EUnrealCanvasMeshDataKind::Vector2;
		EMeshDataContainer Container = EMeshDataContainer::Vector2Array;
	};

	/** The list a parameter holds, if it holds one. */
	TOptional<FMeshDataParam> ClassifyDataParam(const FProperty* P);

	/** "vector2", "polygons": the kind as ListMeshOps names it. */
	const TCHAR* DataKindName(EUnrealCanvasMeshDataKind Kind);

	/** The holder class of a kind's lists. */
	UClass* DataClassOf(EUnrealCanvasMeshDataKind Kind);

	/** Writes Value into a parameter's value (a fresh struct or array of Param's type). */
	void WriteDataParam(const FMeshDataParam& Param, const FMeshDataValue& Value, void* ParamValue);

	/** How many items a parameter's list holds, without copying it (points over all polygons, for Polygons). */
	int64 DataParamNum(const FMeshDataParam& Param, const void* ParamValue);

	/** Points of every outline and hole. */
	int64 CountPolygonPoints(const TArray<UE::Geometry::FGeneralPolygon2d>& Polygons);

	/** Whether a list parameter is one the function reads: by value, by const reference, or by
	 *  non-const reference (UPARAM(ref), which it may also write); not a pure out-param or the return value. */
	bool IsDataInputParam(const FProperty* P);

	/** Reads a parameter's list into Out. A struct whose storage was never set reads as empty. */
	void ReadDataParam(const FMeshDataParam& Param, const void* ParamValue, FMeshDataValue& Out);

	/**
	 * Reads inline items for a list of Kind (RunMeshOps' {"items": [...]}):
	 * [[x, y], ...] for Vector2, [[x, y, z], ...] for Vector3,
	 * [{Rotation, Translation, Scale3D}, ...] for Transform (rotation as pitch,
	 * yaw, roll in degrees), numbers for Index and Scalar, [[r, g, b, a], ...]
	 * for Color (a defaults to 1), [[a, b, c], ...] for Triangle, [[a, b], ...]
	 * for Pair, and [{outer: [[x, y], ...], holes: [[[x, y], ...], ...]}, ...] for
	 * Polygons (a hole wound like its outline is reversed). Numbers must be
	 * finite, and integers whole and in int32 range. False with OutError otherwise.
	 */
	bool DataFromJson(EUnrealCanvasMeshDataKind Kind, const TArray<TSharedPtr<FJsonValue>>& Items, FMeshDataValue& Out, FString& OutError);

	/** Value's items in the same form. A number that is not finite is null, and sets bOutHadNonFinite. */
	FJsonDomBuilder::FArray DataToJson(const FMeshDataValue& Value, bool& bOutHadNonFinite);

	/** Whether every number in Value is finite and at most MaxDataMagnitude in size
	 *  (integers aside), and it holds at most MaxHeldDataItems. OutError says why not. */
	bool CheckDataValue(const FMeshDataValue& Value, FString& OutError);

	/** Hex of the BLAKE3 hash of Value's kind, flags and items. */
	FString DataContentHash(const FMeshDataValue& Value);

	/** Whether Path has the shape of a held list's path. Checked before any lookup (see MakeHeldData). */
	bool IsHeldDataPath(const FString& Path);

	/** A new holder for Value in the transient package, of its kind's class, with its content hash. Game thread. */
	UUnrealCanvasMeshData* MakeHeldData(FMeshDataValue&& Value, const FString& MeshHash);
}
