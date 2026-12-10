// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector.h"
#include "Math/Matrix.h"

#define UE_API MUTABLERUNTIME_API


namespace UE::Mutable::Private
{
	struct FPrimitiveExpr
	{
		struct FPlane
		{
			FVector3f Position;
			FVector3f Normal;
		};

		struct FSphere
		{
			FVector3f Position;
			float     Radius;
		};
		
		struct FOrientedBox
		{
			FMatrix44f Transform;
			FVector3f  Radius;
		};

		struct FCapsule
		{
			FMatrix44f Transform;
			float HalfHeight;
			float Radius;
		};
		union FPrimitiveUnion
		{
			FPlane       Plane;
			FSphere      Sphere;
			FOrientedBox OrientedBox;
			FCapsule     Capsule;
		};

		enum class EOpType : uint8
		{
			Union,
			Intersection,
			Subtraction,
			Negate,
			ExclusiveOr,
		};

		enum class EPrimitiveType : uint8
		{
			Plane,
			Sphere,
			OrientedBox,
			Capsule,
		};
		
		union FOpOrPrimitiveUnion
		{
			EOpType OpType;
			EPrimitiveType PrimitiveType;
		};

		struct FOpTreeNode
		{
			static constexpr int32 MaxNumOperants = 2;

			uint8 NumOperants;
			FOpOrPrimitiveUnion OpTypeOrPrimitive;
			int32 Operants[MaxNumOperants];
		};

		TArray<FOpTreeNode, TInlineAllocator<1>> OpTree;
		TArray<FPrimitiveUnion, TInlineAllocator<1>> Primitives;
	};

	FORCEINLINE bool IsPrimitiveNode(const FPrimitiveExpr::FOpTreeNode& Node)
	{
		return Node.NumOperants == 0;
	}

	FORCEINLINE FPrimitiveExpr::EPrimitiveType GetPrimitiveType(const FPrimitiveExpr::FOpTreeNode& Node)
	{
		check(IsPrimitiveNode(Node));

		return Node.OpTypeOrPrimitive.PrimitiveType; 
	}

	FORCEINLINE FPrimitiveExpr::EOpType GetOpType(const FPrimitiveExpr::FOpTreeNode& Node)
	{
		check(!IsPrimitiveNode(Node));

		return Node.OpTypeOrPrimitive.OpType; 
	}

	FORCEINLINE const FPrimitiveExpr::FSphere& GetAsSphere(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TConstArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		check(GetPrimitiveType(PrimitiveNode) == FPrimitiveExpr::EPrimitiveType::Sphere);
		check(Primitives.IsValidIndex(*PrimitiveNode.Operants));

		return Primitives[*PrimitiveNode.Operants].Sphere;
	}

	FORCEINLINE FPrimitiveExpr::FSphere& GetAsSphere(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		return const_cast<FPrimitiveExpr::FSphere&>(GetAsSphere(PrimitiveNode, MakeConstArrayView(Primitives)));
	}

	FORCEINLINE const FPrimitiveExpr::FPlane& GetAsPlane(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TConstArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		check(GetPrimitiveType(PrimitiveNode) == FPrimitiveExpr::EPrimitiveType::Plane);
		check(Primitives.IsValidIndex(*PrimitiveNode.Operants));

		return Primitives[*PrimitiveNode.Operants].Plane;
	}

	FORCEINLINE FPrimitiveExpr::FPlane& GetAsPlane(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		return const_cast<FPrimitiveExpr::FPlane&>(GetAsPlane(PrimitiveNode, MakeConstArrayView(Primitives)));
	}

	FORCEINLINE const FPrimitiveExpr::FOrientedBox& GetAsOrinetedBox(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TConstArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		check(GetPrimitiveType(PrimitiveNode) == FPrimitiveExpr::EPrimitiveType::OrientedBox);
		check(Primitives.IsValidIndex(*PrimitiveNode.Operants));

		return Primitives[*PrimitiveNode.Operants].OrientedBox;
	}

	FORCEINLINE FPrimitiveExpr::FOrientedBox& GetAsOrinetedBox(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		return const_cast<FPrimitiveExpr::FOrientedBox&>(GetAsOrinetedBox(PrimitiveNode, MakeConstArrayView(Primitives)));
	}

	FORCEINLINE const FPrimitiveExpr::FCapsule& GetAsCapsule(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TConstArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		check(GetPrimitiveType(PrimitiveNode) == FPrimitiveExpr::EPrimitiveType::Capsule);
		check(Primitives.IsValidIndex(*PrimitiveNode.Operants));

		return Primitives[*PrimitiveNode.Operants].Capsule;
	}

	FORCEINLINE FPrimitiveExpr::FCapsule& GetAsCapsule(const FPrimitiveExpr::FOpTreeNode& PrimitiveNode, TArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives)
	{
		return const_cast<FPrimitiveExpr::FCapsule&>(GetAsCapsule(PrimitiveNode, MakeConstArrayView(Primitives)));
	}

	UE_API uint32 BufferSizeSerialize(const FPrimitiveExpr& InValue);
	UE_API void BufferSerialize(TArrayView<uint8> OutBuffer, const FPrimitiveExpr& InValue);
	UE_API void BufferUnserialize(const TArrayView<uint8> InBuffer, FPrimitiveExpr& OutValue);

	UE_API uint32 ComputeHash(const FPrimitiveExpr& InValue);
	UE_API bool EqualCompare(const FPrimitiveExpr& A, const FPrimitiveExpr& B);

	/* Makes an empty primitive as a Sphere of radius 0 */
	UE_API FPrimitiveExpr MakeEmpty();

	FORCEINLINE bool operator==(const FPrimitiveExpr& A, const FPrimitiveExpr& B)
	{
		return EqualCompare(A, B);
	}

	inline uint32 GetTypeHash(const FPrimitiveExpr::EOpType& OpType)
	{
		return static_cast<uint32>(OpType);
	}
}

#undef UE_API
