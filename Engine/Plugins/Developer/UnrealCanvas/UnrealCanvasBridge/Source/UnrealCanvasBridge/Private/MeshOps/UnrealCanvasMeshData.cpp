// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshData.h"

#include "Dom/JsonObject.h"
#include "Hash/Blake3.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::UnrealCanvasBridge::MeshOps
{
	// Named, not anonymous: unity builds put this file beside others with helpers of the same names.
	namespace MeshDataLocals
	{
		/** Held lists are named UnrealCanvasMeshData_<GUID digits> in the transient package. */
		const TCHAR* const HeldDataPrefix = TEXT(".UnrealCanvasMeshData_");

		bool IsStruct(const FProperty* P, const UScriptStruct* Struct)
		{
			const FStructProperty* SP = CastField<FStructProperty>(P);
			return SP && SP->Struct == Struct;
		}

		TOptional<FMeshDataParam> ClassifyArrayInner(const FProperty* Inner)
		{
			using K = EUnrealCanvasMeshDataKind;
			using C = EMeshDataContainer;
			if (IsStruct(Inner, TBaseStructure<FVector2D>::Get())) { return FMeshDataParam{ K::Vector2, C::Vector2Array }; }
			if (IsStruct(Inner, TBaseStructure<FVector>::Get())) { return FMeshDataParam{ K::Vector3, C::Vector3Array }; }
			if (IsStruct(Inner, TBaseStructure<FTransform>::Get())) { return FMeshDataParam{ K::Transform, C::TransformArray }; }
			if (IsStruct(Inner, TBaseStructure<FLinearColor>::Get())) { return FMeshDataParam{ K::Color, C::ColorArray }; }
			if (IsStruct(Inner, TBaseStructure<FIntVector>::Get())) { return FMeshDataParam{ K::Triangle, C::IntVectorArray }; }
			if (IsStruct(Inner, TBaseStructure<FIntPoint>::Get())) { return FMeshDataParam{ K::Pair, C::IntPointArray }; }
			if (Inner->IsA<FIntProperty>()) { return FMeshDataParam{ K::Index, C::IntArray }; }
			if (Inner->IsA<FDoubleProperty>()) { return FMeshDataParam{ K::Scalar, C::DoubleArray }; }
			if (Inner->IsA<FFloatProperty>()) { return FMeshDataParam{ K::Scalar, C::FloatArray }; }
			return {};
		}

		bool ReadItemNumber(const TSharedPtr<FJsonValue>& V, double& Out)
		{
			return V.IsValid() && V->TryGetNumber(Out) && FMath::IsFinite(Out);
		}

		bool ReadItemInt(const TSharedPtr<FJsonValue>& V, int32& Out)
		{
			double D = 0.0;
			if (!ReadItemNumber(V, D) || D != FMath::RoundToDouble(D) || D < double(MIN_int32) || D > double(MAX_int32))
			{
				return false;
			}
			Out = int32(D);
			return true;
		}

		/** Reads exactly N numbers (or N - 1, with Default for the last, when bLastOptional). */
		bool ReadItemNumbers(const TSharedPtr<FJsonValue>& V, int32 N, double* Out, bool bLastOptional = false, double Default = 0.0)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!V.IsValid() || !V->TryGetArray(Arr) || !(Arr->Num() == N || (bLastOptional && Arr->Num() == N - 1)))
			{
				return false;
			}
			for (int32 I = 0; I < N; ++I)
			{
				if (I >= Arr->Num())
				{
					Out[I] = Default;
				}
				else if (!ReadItemNumber((*Arr)[I], Out[I]))
				{
					return false;
				}
			}
			return true;
		}

		bool ReadItemInts(const TSharedPtr<FJsonValue>& V, int32 N, int32* Out)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!V.IsValid() || !V->TryGetArray(Arr) || Arr->Num() != N)
			{
				return false;
			}
			for (int32 I = 0; I < N; ++I)
			{
				if (!ReadItemInt((*Arr)[I], Out[I]))
				{
					return false;
				}
			}
			return true;
		}

		bool ReadItemPoints(const TSharedPtr<FJsonValue>& V, TArray<FVector2D>& Out, int64& InOutPoints)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!V.IsValid() || !V->TryGetArray(Arr))
			{
				return false;
			}
			InOutPoints += Arr->Num();
			if (InOutPoints > MaxDataItems)
			{
				return false;
			}
			Out.Reserve(Arr->Num());
			for (const TSharedPtr<FJsonValue>& Item : *Arr)
			{
				double XY[2] = {};
				if (!ReadItemNumbers(Item, 2, XY))
				{
					return false;
				}
				Out.Emplace(XY[0], XY[1]);
			}
			return true;
		}

		TSharedPtr<FJsonValue> ItemNumberJson(double D, bool& bOutHadNonFinite)
		{
			if (!FMath::IsFinite(D))
			{
				bOutHadNonFinite = true;
				return MakeShared<FJsonValueNull>();
			}
			return MakeShared<FJsonValueNumber>(D);
		}

		FJsonDomBuilder::FArray ItemNumbersJson(std::initializer_list<double> Numbers, bool& bOutHadNonFinite)
		{
			FJsonDomBuilder::FArray Out;
			for (const double D : Numbers)
			{
				Out.Add(ItemNumberJson(D, bOutHadNonFinite));
			}
			return Out;
		}

		FJsonDomBuilder::FArray ItemPointsJson(const TArray<UE::Math::TVector2<double>>& Points, bool& bOutHadNonFinite)
		{
			FJsonDomBuilder::FArray Out;
			for (const FVector2D& P : Points)
			{
				Out.Add(ItemNumbersJson({ P.X, P.Y }, bOutHadNonFinite));
			}
			return Out;
		}

		void HashBytes(FBlake3& Hasher, const void* Data, int64 Size)
		{
			Hasher.Update(Data, uint64(Size));
		}

		template <typename T>
		void HashArray(FBlake3& Hasher, const TArray<T>& Items)
		{
			const int64 Num = Items.Num();
			HashBytes(Hasher, &Num, sizeof(Num));
			HashBytes(Hasher, Items.GetData(), Num * int64(sizeof(T)));
		}
	}

	int32 FMeshDataValue::Num() const
	{
		switch (Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2: return Vector2s.Num();
		case EUnrealCanvasMeshDataKind::Vector3: return Vector3s.Num();
		case EUnrealCanvasMeshDataKind::Transform: return Transforms.Num();
		case EUnrealCanvasMeshDataKind::Index: return Indices.Num();
		case EUnrealCanvasMeshDataKind::Scalar: return Scalars.Num();
		case EUnrealCanvasMeshDataKind::Color: return Colors.Num();
		case EUnrealCanvasMeshDataKind::Triangle: return Triangles.Num();
		case EUnrealCanvasMeshDataKind::Pair: return Pairs.Num();
		case EUnrealCanvasMeshDataKind::Polygons: return Polygons.Num();
		}
		return 0;
	}

	int64 FMeshDataValue::NumPoints() const
	{
		return Kind == EUnrealCanvasMeshDataKind::Polygons ? CountPolygonPoints(Polygons) : Num();
	}

	int64 CountPolygonPoints(const TArray<UE::Geometry::FGeneralPolygon2d>& Polygons)
	{
		int64 Points = 0;
		for (const UE::Geometry::FGeneralPolygon2d& Polygon : Polygons)
		{
			Points += Polygon.GetOuter().VertexCount();
			for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
			{
				Points += Hole.VertexCount();
			}
		}
		return Points;
	}

	bool IsDataInputParam(const FProperty* P)
	{
		const bool bOut = P->HasAnyPropertyFlags(CPF_OutParm) && !P->HasAnyPropertyFlags(CPF_ConstParm | CPF_ReferenceParm);
		return !P->HasAnyPropertyFlags(CPF_ReturnParm) && !bOut;
	}

	TOptional<FMeshDataParam> ClassifyDataParam(const FProperty* P)
	{
		using namespace MeshDataLocals;
		using K = EUnrealCanvasMeshDataKind;
		using C = EMeshDataContainer;
		if (const FArrayProperty* AP = CastField<FArrayProperty>(P))
		{
			return ClassifyArrayInner(AP->Inner);
		}
		const FStructProperty* SP = CastField<FStructProperty>(P);
		if (!SP || P->ArrayDim != 1)
		{
			return {};
		}
		const UScriptStruct* S = SP->Struct;
		if (S == FGeometryScriptIndexList::StaticStruct()) { return FMeshDataParam{ K::Index, C::IndexList }; }
		if (S == FGeometryScriptTriangleList::StaticStruct()) { return FMeshDataParam{ K::Triangle, C::TriangleList }; }
		if (S == FGeometryScriptScalarList::StaticStruct()) { return FMeshDataParam{ K::Scalar, C::ScalarList }; }
		if (S == FGeometryScriptVectorList::StaticStruct()) { return FMeshDataParam{ K::Vector3, C::VectorList }; }
		if (S == FGeometryScriptUVList::StaticStruct()) { return FMeshDataParam{ K::Vector2, C::UVList }; }
		if (S == FGeometryScriptColorList::StaticStruct()) { return FMeshDataParam{ K::Color, C::ColorList }; }
		if (S == FGeometryScriptPolyPath::StaticStruct()) { return FMeshDataParam{ K::Vector3, C::PolyPath }; }
		if (S == FGeometryScriptSimplePolygon::StaticStruct()) { return FMeshDataParam{ K::Vector2, C::SimplePolygon }; }
		if (S == FGeometryScriptGeneralPolygonList::StaticStruct()) { return FMeshDataParam{ K::Polygons, C::PolygonList }; }
		return {};
	}

	const TCHAR* DataKindName(EUnrealCanvasMeshDataKind Kind)
	{
		switch (Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2: return TEXT("vector2");
		case EUnrealCanvasMeshDataKind::Vector3: return TEXT("vector3");
		case EUnrealCanvasMeshDataKind::Transform: return TEXT("transform");
		case EUnrealCanvasMeshDataKind::Index: return TEXT("index");
		case EUnrealCanvasMeshDataKind::Scalar: return TEXT("scalar");
		case EUnrealCanvasMeshDataKind::Color: return TEXT("color");
		case EUnrealCanvasMeshDataKind::Triangle: return TEXT("triangle");
		case EUnrealCanvasMeshDataKind::Pair: return TEXT("pair");
		case EUnrealCanvasMeshDataKind::Polygons: return TEXT("polygons");
		}
		return TEXT("");
	}

	UClass* DataClassOf(EUnrealCanvasMeshDataKind Kind)
	{
		switch (Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2: return UUnrealCanvasVector2List::StaticClass();
		case EUnrealCanvasMeshDataKind::Vector3: return UUnrealCanvasVector3List::StaticClass();
		case EUnrealCanvasMeshDataKind::Transform: return UUnrealCanvasTransformList::StaticClass();
		case EUnrealCanvasMeshDataKind::Index: return UUnrealCanvasIndexList::StaticClass();
		case EUnrealCanvasMeshDataKind::Scalar: return UUnrealCanvasScalarList::StaticClass();
		case EUnrealCanvasMeshDataKind::Color: return UUnrealCanvasColorList::StaticClass();
		case EUnrealCanvasMeshDataKind::Triangle: return UUnrealCanvasTriangleList::StaticClass();
		case EUnrealCanvasMeshDataKind::Pair: return UUnrealCanvasPairList::StaticClass();
		case EUnrealCanvasMeshDataKind::Polygons: return UUnrealCanvasPolygonList::StaticClass();
		}
		return nullptr;
	}

	void WriteDataParam(const FMeshDataParam& Param, const FMeshDataValue& Value, void* ParamValue)
	{
		using C = EMeshDataContainer;
		switch (Param.Container)
		{
		case C::Vector2Array: *static_cast<TArray<FVector2D>*>(ParamValue) = Value.Vector2s; break;
		case C::Vector3Array: *static_cast<TArray<FVector>*>(ParamValue) = Value.Vector3s; break;
		case C::TransformArray: *static_cast<TArray<FTransform>*>(ParamValue) = Value.Transforms; break;
		case C::IntArray: *static_cast<TArray<int32>*>(ParamValue) = Value.Indices; break;
		case C::DoubleArray: *static_cast<TArray<double>*>(ParamValue) = Value.Scalars; break;
		case C::FloatArray:
		{
			TArray<float>& Floats = *static_cast<TArray<float>*>(ParamValue);
			Floats.Reset(Value.Scalars.Num());
			for (const double D : Value.Scalars)
			{
				Floats.Add(float(D));
			}
			break;
		}
		case C::ColorArray: *static_cast<TArray<FLinearColor>*>(ParamValue) = Value.Colors; break;
		case C::IntVectorArray: *static_cast<TArray<FIntVector>*>(ParamValue) = Value.Triangles; break;
		case C::IntPointArray: *static_cast<TArray<FIntPoint>*>(ParamValue) = Value.Pairs; break;
		case C::IndexList:
		{
			FGeometryScriptIndexList& L = *static_cast<FGeometryScriptIndexList*>(ParamValue);
			L.List = MakeShared<TArray<int>>(Value.Indices);
			L.IndexType = Value.IndexType;
			break;
		}
		case C::TriangleList: static_cast<FGeometryScriptTriangleList*>(ParamValue)->List = MakeShared<TArray<FIntVector>>(Value.Triangles); break;
		case C::ScalarList: static_cast<FGeometryScriptScalarList*>(ParamValue)->List = MakeShared<TArray<double>>(Value.Scalars); break;
		case C::VectorList: static_cast<FGeometryScriptVectorList*>(ParamValue)->List = MakeShared<TArray<FVector>>(Value.Vector3s); break;
		case C::UVList: static_cast<FGeometryScriptUVList*>(ParamValue)->List = MakeShared<TArray<FVector2D>>(Value.Vector2s); break;
		case C::ColorList: static_cast<FGeometryScriptColorList*>(ParamValue)->List = MakeShared<TArray<FLinearColor>>(Value.Colors); break;
		case C::PolyPath:
		{
			FGeometryScriptPolyPath& Path = *static_cast<FGeometryScriptPolyPath*>(ParamValue);
			Path.Path = MakeShared<TArray<FVector>>(Value.Vector3s);
			Path.bClosedLoop = Value.bClosed;
			break;
		}
		case C::SimplePolygon: static_cast<FGeometryScriptSimplePolygon*>(ParamValue)->Vertices = MakeShared<TArray<FVector2D>>(Value.Vector2s); break;
		case C::PolygonList: static_cast<FGeometryScriptGeneralPolygonList*>(ParamValue)->Polygons = MakeShared<TArray<UE::Geometry::FGeneralPolygon2d>>(Value.Polygons); break;
		}
	}

	int64 DataParamNum(const FMeshDataParam& Param, const void* ParamValue)
	{
		using C = EMeshDataContainer;
		auto Shared = [](const auto& Ptr) -> int64 { return Ptr.IsValid() ? Ptr->Num() : 0; };
		switch (Param.Container)
		{
		case C::Vector2Array: return static_cast<const TArray<FVector2D>*>(ParamValue)->Num();
		case C::Vector3Array: return static_cast<const TArray<FVector>*>(ParamValue)->Num();
		case C::TransformArray: return static_cast<const TArray<FTransform>*>(ParamValue)->Num();
		case C::IntArray: return static_cast<const TArray<int32>*>(ParamValue)->Num();
		case C::DoubleArray: return static_cast<const TArray<double>*>(ParamValue)->Num();
		case C::FloatArray: return static_cast<const TArray<float>*>(ParamValue)->Num();
		case C::ColorArray: return static_cast<const TArray<FLinearColor>*>(ParamValue)->Num();
		case C::IntVectorArray: return static_cast<const TArray<FIntVector>*>(ParamValue)->Num();
		case C::IntPointArray: return static_cast<const TArray<FIntPoint>*>(ParamValue)->Num();
		case C::IndexList: return Shared(static_cast<const FGeometryScriptIndexList*>(ParamValue)->List);
		case C::TriangleList: return Shared(static_cast<const FGeometryScriptTriangleList*>(ParamValue)->List);
		case C::ScalarList: return Shared(static_cast<const FGeometryScriptScalarList*>(ParamValue)->List);
		case C::VectorList: return Shared(static_cast<const FGeometryScriptVectorList*>(ParamValue)->List);
		case C::UVList: return Shared(static_cast<const FGeometryScriptUVList*>(ParamValue)->List);
		case C::ColorList: return Shared(static_cast<const FGeometryScriptColorList*>(ParamValue)->List);
		case C::PolyPath: return Shared(static_cast<const FGeometryScriptPolyPath*>(ParamValue)->Path);
		case C::SimplePolygon: return Shared(static_cast<const FGeometryScriptSimplePolygon*>(ParamValue)->Vertices);
		case C::PolygonList:
		{
			const FGeometryScriptGeneralPolygonList& L = *static_cast<const FGeometryScriptGeneralPolygonList*>(ParamValue);
			return L.Polygons.IsValid() ? CountPolygonPoints(*L.Polygons) : 0;
		}
		}
		return 0;
	}

	void ReadDataParam(const FMeshDataParam& Param, const void* ParamValue, FMeshDataValue& Out)
	{
		using C = EMeshDataContainer;
		Out = FMeshDataValue();
		Out.Kind = Param.Kind;
		auto Copy = [](const auto& Shared, auto& To)
		{
			if (Shared.IsValid())
			{
				To = *Shared;
			}
		};
		switch (Param.Container)
		{
		case C::Vector2Array: Out.Vector2s = *static_cast<const TArray<FVector2D>*>(ParamValue); break;
		case C::Vector3Array: Out.Vector3s = *static_cast<const TArray<FVector>*>(ParamValue); break;
		case C::TransformArray: Out.Transforms = *static_cast<const TArray<FTransform>*>(ParamValue); break;
		case C::IntArray: Out.Indices = *static_cast<const TArray<int32>*>(ParamValue); break;
		case C::DoubleArray: Out.Scalars = *static_cast<const TArray<double>*>(ParamValue); break;
		case C::FloatArray:
			for (const float F : *static_cast<const TArray<float>*>(ParamValue))
			{
				Out.Scalars.Add(F);
			}
			break;
		case C::ColorArray: Out.Colors = *static_cast<const TArray<FLinearColor>*>(ParamValue); break;
		case C::IntVectorArray: Out.Triangles = *static_cast<const TArray<FIntVector>*>(ParamValue); break;
		case C::IntPointArray: Out.Pairs = *static_cast<const TArray<FIntPoint>*>(ParamValue); break;
		case C::IndexList:
		{
			const FGeometryScriptIndexList& L = *static_cast<const FGeometryScriptIndexList*>(ParamValue);
			Copy(L.List, Out.Indices);
			Out.IndexType = L.IndexType;
			break;
		}
		case C::TriangleList: Copy(static_cast<const FGeometryScriptTriangleList*>(ParamValue)->List, Out.Triangles); break;
		case C::ScalarList: Copy(static_cast<const FGeometryScriptScalarList*>(ParamValue)->List, Out.Scalars); break;
		case C::VectorList: Copy(static_cast<const FGeometryScriptVectorList*>(ParamValue)->List, Out.Vector3s); break;
		case C::UVList: Copy(static_cast<const FGeometryScriptUVList*>(ParamValue)->List, Out.Vector2s); break;
		case C::ColorList: Copy(static_cast<const FGeometryScriptColorList*>(ParamValue)->List, Out.Colors); break;
		case C::PolyPath:
		{
			const FGeometryScriptPolyPath& Path = *static_cast<const FGeometryScriptPolyPath*>(ParamValue);
			Copy(Path.Path, Out.Vector3s);
			Out.bClosed = Path.bClosedLoop;
			break;
		}
		case C::SimplePolygon:
			Copy(static_cast<const FGeometryScriptSimplePolygon*>(ParamValue)->Vertices, Out.Vector2s);
			Out.bClosed = true;
			break;
		case C::PolygonList: Copy(static_cast<const FGeometryScriptGeneralPolygonList*>(ParamValue)->Polygons, Out.Polygons); break;
		}
	}

	bool DataFromJson(EUnrealCanvasMeshDataKind Kind, const TArray<TSharedPtr<FJsonValue>>& Items, FMeshDataValue& Out, FString& OutError)
	{
		using namespace MeshDataLocals;
		using K = EUnrealCanvasMeshDataKind;
		Out = FMeshDataValue();
		Out.Kind = Kind;
		if (Items.Num() > MaxDataItems)
		{
			OutError = FString::Printf(TEXT("%d items; a list holds at most %d."), Items.Num(), MaxDataItems);
			return false;
		}
		int64 Points = 0;
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			const TSharedPtr<FJsonValue>& Item = Items[I];
			bool bOk = false;
			switch (Kind)
			{
			case K::Vector2:
			{
				double V[2] = {};
				bOk = ReadItemNumbers(Item, 2, V);
				Out.Vector2s.Emplace(V[0], V[1]);
				break;
			}
			case K::Vector3:
			{
				double V[3] = {};
				bOk = ReadItemNumbers(Item, 3, V);
				Out.Vector3s.Emplace(V[0], V[1], V[2]);
				break;
			}
			case K::Transform:
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				double R[3] = { 0, 0, 0 };
				double T[3] = { 0, 0, 0 };
				double S[3] = { 1, 1, 1 };
				bOk = Item.IsValid() && Item->TryGetObject(Obj);
				if (bOk)
				{
					for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : (*Obj)->Values)
					{
						const FString Key(Field.Key);
						double* To = Key == TEXT("Rotation") ? R : Key == TEXT("Translation") ? T : Key == TEXT("Scale3D") ? S : nullptr;
						bOk &= To && ReadItemNumbers(Field.Value, 3, To);
					}
				}
				Out.Transforms.Emplace(FRotator(R[0], R[1], R[2]), FVector(T[0], T[1], T[2]), FVector(S[0], S[1], S[2]));
				break;
			}
			case K::Index:
			{
				int32 V = 0;
				bOk = ReadItemInt(Item, V);
				Out.Indices.Add(V);
				break;
			}
			case K::Scalar:
			{
				double V = 0.0;
				bOk = ReadItemNumber(Item, V);
				Out.Scalars.Add(V);
				break;
			}
			case K::Color:
			{
				double V[4] = {};
				bOk = ReadItemNumbers(Item, 4, V, /*bLastOptional*/ true, 1.0);
				Out.Colors.Emplace(float(V[0]), float(V[1]), float(V[2]), float(V[3]));
				break;
			}
			case K::Triangle:
			{
				int32 V[3] = {};
				bOk = ReadItemInts(Item, 3, V);
				Out.Triangles.Emplace(V[0], V[1], V[2]);
				break;
			}
			case K::Pair:
			{
				int32 V[2] = {};
				bOk = ReadItemInts(Item, 2, V);
				Out.Pairs.Emplace(V[0], V[1]);
				break;
			}
			case K::Polygons:
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				TArray<FVector2D> Outer;
				bOk = Item.IsValid() && Item->TryGetObject(Obj) && ReadItemPoints((*Obj)->TryGetField(TEXT("outer")), Outer, Points);
				if (!bOk)
				{
					break;
				}
				UE::Geometry::FGeneralPolygon2d Polygon{ UE::Geometry::FPolygon2d(Outer) };
				if (const TSharedPtr<FJsonValue> HolesField = (*Obj)->TryGetField(TEXT("holes")))
				{
					const TArray<TSharedPtr<FJsonValue>>* Holes = nullptr;
					bOk = HolesField->TryGetArray(Holes);
					for (int32 H = 0; bOk && H < Holes->Num(); ++H)
					{
						TArray<FVector2D> HolePoints;
						bOk = ReadItemPoints((*Holes)[H], HolePoints, Points);
						UE::Geometry::FPolygon2d Hole(HolePoints);
						if (Hole.IsClockwise() == Polygon.OuterIsClockwise())
						{
							Hole.Reverse();
						}
						Polygon.AddHole(MoveTemp(Hole), /*bCheckContainment*/ false, /*bCheckOrientation*/ false);
					}
				}
				Out.Polygons.Add(MoveTemp(Polygon));
				break;
			}
			}
			if (!bOk)
			{
				OutError = Kind == K::Polygons && Points > MaxDataItems
					? FString::Printf(TEXT("the polygons have more than %d points."), MaxDataItems)
					: FString::Printf(TEXT("item %d is not a %s item (finite numbers%s)."), I, DataKindName(Kind),
						Kind == K::Index || Kind == K::Triangle || Kind == K::Pair ? TEXT(", whole and in int32 range") : TEXT(""));
				return false;
			}
		}
		return true;
	}

	FJsonDomBuilder::FArray DataToJson(const FMeshDataValue& Value, bool& bOutHadNonFinite)
	{
		using namespace MeshDataLocals;
		using K = EUnrealCanvasMeshDataKind;
		FJsonDomBuilder::FArray Out;
		switch (Value.Kind)
		{
		case K::Vector2: return ItemPointsJson(Value.Vector2s, bOutHadNonFinite);
		case K::Vector3:
			for (const FVector& V : Value.Vector3s)
			{
				Out.Add(ItemNumbersJson({ V.X, V.Y, V.Z }, bOutHadNonFinite));
			}
			break;
		case K::Transform:
			for (const FTransform& T : Value.Transforms)
			{
				const FRotator R = T.Rotator();
				const FVector L = T.GetLocation();
				const FVector S = T.GetScale3D();
				FJsonDomBuilder::FObject Item;
				Item.Set(TEXT("Rotation"), ItemNumbersJson({ R.Pitch, R.Yaw, R.Roll }, bOutHadNonFinite));
				Item.Set(TEXT("Translation"), ItemNumbersJson({ L.X, L.Y, L.Z }, bOutHadNonFinite));
				Item.Set(TEXT("Scale3D"), ItemNumbersJson({ S.X, S.Y, S.Z }, bOutHadNonFinite));
				Out.Add(Item);
			}
			break;
		case K::Index:
			for (const int32 I : Value.Indices)
			{
				Out.Add(I);
			}
			break;
		case K::Scalar:
			for (const double D : Value.Scalars)
			{
				Out.Add(ItemNumberJson(D, bOutHadNonFinite));
			}
			break;
		case K::Color:
			for (const FLinearColor& C : Value.Colors)
			{
				Out.Add(ItemNumbersJson({ C.R, C.G, C.B, C.A }, bOutHadNonFinite));
			}
			break;
		case K::Triangle:
			for (const FIntVector& T : Value.Triangles)
			{
				Out.Add(ItemNumbersJson({ double(T.X), double(T.Y), double(T.Z) }, bOutHadNonFinite));
			}
			break;
		case K::Pair:
			for (const FIntPoint& P : Value.Pairs)
			{
				Out.Add(ItemNumbersJson({ double(P.X), double(P.Y) }, bOutHadNonFinite));
			}
			break;
		case K::Polygons:
			for (const UE::Geometry::FGeneralPolygon2d& Polygon : Value.Polygons)
			{
				FJsonDomBuilder::FObject Item;
				Item.Set(TEXT("outer"), ItemPointsJson(Polygon.GetOuter().GetVertices(), bOutHadNonFinite));
				FJsonDomBuilder::FArray Holes;
				for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
				{
					Holes.Add(ItemPointsJson(Hole.GetVertices(), bOutHadNonFinite));
				}
				Item.Set(TEXT("holes"), Holes);
				Out.Add(Item);
			}
			break;
		}
		return Out;
	}

	bool CheckDataValue(const FMeshDataValue& Value, FString& OutError)
	{
		if (Value.NumPoints() > MaxHeldDataItems)
		{
			OutError = FString::Printf(TEXT("has %lld items; a list holds at most %d."), Value.NumPoints(), MaxHeldDataItems);
			return false;
		}
		int32 Index = 0;
		auto Ok = [](double D)
		{
			return FMath::IsFinite(D) && FMath::Abs(D) <= MaxDataMagnitude;
		};
		auto Fail = [&OutError, &Index]()
		{
			OutError = FString::Printf(TEXT("has a number at item %d that is infinite, not a number, or larger than %g."), Index, MaxDataMagnitude);
			return false;
		};
		switch (Value.Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2:
			for (; Index < Value.Vector2s.Num(); ++Index)
			{
				if (!Ok(Value.Vector2s[Index].X) || !Ok(Value.Vector2s[Index].Y)) { return Fail(); }
			}
			break;
		case EUnrealCanvasMeshDataKind::Vector3:
			for (; Index < Value.Vector3s.Num(); ++Index)
			{
				const FVector& V = Value.Vector3s[Index];
				if (!Ok(V.X) || !Ok(V.Y) || !Ok(V.Z)) { return Fail(); }
			}
			break;
		case EUnrealCanvasMeshDataKind::Transform:
			for (; Index < Value.Transforms.Num(); ++Index)
			{
				const FTransform& T = Value.Transforms[Index];
				const FQuat Q = T.GetRotation();
				const FVector L = T.GetLocation();
				const FVector S = T.GetScale3D();
				if (!Ok(Q.X) || !Ok(Q.Y) || !Ok(Q.Z) || !Ok(Q.W) || !Ok(L.X) || !Ok(L.Y) || !Ok(L.Z) || !Ok(S.X) || !Ok(S.Y) || !Ok(S.Z)) { return Fail(); }
			}
			break;
		case EUnrealCanvasMeshDataKind::Scalar:
			for (; Index < Value.Scalars.Num(); ++Index)
			{
				if (!Ok(Value.Scalars[Index])) { return Fail(); }
			}
			break;
		case EUnrealCanvasMeshDataKind::Color:
			for (; Index < Value.Colors.Num(); ++Index)
			{
				const FLinearColor& C = Value.Colors[Index];
				if (!Ok(C.R) || !Ok(C.G) || !Ok(C.B) || !Ok(C.A)) { return Fail(); }
			}
			break;
		case EUnrealCanvasMeshDataKind::Polygons:
			for (; Index < Value.Polygons.Num(); ++Index)
			{
				const UE::Geometry::FGeneralPolygon2d& Polygon = Value.Polygons[Index];
				for (const FVector2D& P : Polygon.GetOuter().GetVertices())
				{
					if (!Ok(P.X) || !Ok(P.Y)) { return Fail(); }
				}
				for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
				{
					for (const FVector2D& P : Hole.GetVertices())
					{
						if (!Ok(P.X) || !Ok(P.Y)) { return Fail(); }
					}
				}
			}
			break;
		case EUnrealCanvasMeshDataKind::Index:
		case EUnrealCanvasMeshDataKind::Triangle:
		case EUnrealCanvasMeshDataKind::Pair:
			break;
		}
		return true;
	}

	FString DataContentHash(const FMeshDataValue& Value)
	{
		using namespace MeshDataLocals;
		FBlake3 Hasher;
		const uint8 Header[3] = { uint8(Value.Kind), uint8(Value.bClosed), uint8(Value.IndexType) };
		HashBytes(Hasher, Header, sizeof(Header));
		switch (Value.Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2: HashArray(Hasher, Value.Vector2s); break;
		case EUnrealCanvasMeshDataKind::Vector3: HashArray(Hasher, Value.Vector3s); break;
		case EUnrealCanvasMeshDataKind::Transform:
			for (const FTransform& T : Value.Transforms)
			{
				const FQuat Q = T.GetRotation();
				const FVector L = T.GetLocation();
				const FVector S = T.GetScale3D();
				const double Parts[10] = { Q.X, Q.Y, Q.Z, Q.W, L.X, L.Y, L.Z, S.X, S.Y, S.Z };
				HashBytes(Hasher, Parts, sizeof(Parts));
			}
			break;
		case EUnrealCanvasMeshDataKind::Index: HashArray(Hasher, Value.Indices); break;
		case EUnrealCanvasMeshDataKind::Scalar: HashArray(Hasher, Value.Scalars); break;
		case EUnrealCanvasMeshDataKind::Color: HashArray(Hasher, Value.Colors); break;
		case EUnrealCanvasMeshDataKind::Triangle: HashArray(Hasher, Value.Triangles); break;
		case EUnrealCanvasMeshDataKind::Pair: HashArray(Hasher, Value.Pairs); break;
		case EUnrealCanvasMeshDataKind::Polygons:
			for (const UE::Geometry::FGeneralPolygon2d& Polygon : Value.Polygons)
			{
				HashArray(Hasher, Polygon.GetOuter().GetVertices());
				const int64 Holes = Polygon.GetHoles().Num();
				HashBytes(Hasher, &Holes, sizeof(Holes));
				for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
				{
					HashArray(Hasher, Hole.GetVertices());
				}
			}
			break;
		}
		return LexToString(Hasher.Finalize());
	}

	bool IsHeldDataPath(const FString& Path)
	{
		using namespace MeshDataLocals;
		const FString Prefix = GetTransientPackage()->GetPathName() + HeldDataPrefix;
		if (Path.Len() != Prefix.Len() + 32 || !Path.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			return false;
		}
		for (int32 I = Prefix.Len(); I < Path.Len(); ++I)
		{
			if (!FChar::IsHexDigit(Path[I]))
			{
				return false;
			}
		}
		return true;
	}

	UUnrealCanvasMeshData* MakeHeldData(FMeshDataValue&& Value, const FString& MeshHash)
	{
		using namespace MeshDataLocals;
		check(IsInGameThread());
		const FName Name(*(FString(HeldDataPrefix + 1) + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		UUnrealCanvasMeshData* Held = NewObject<UUnrealCanvasMeshData>(GetTransientPackage(), DataClassOf(Value.Kind), Name, RF_Transient);
		Held->ContentHash = DataContentHash(Value);
		Held->MeshHash = MeshHash;
		Held->Value = MoveTemp(Value);
		return Held;
	}
}
