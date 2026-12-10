// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/PrimitiveExpr.h"
#include "Hash/xxhash.h"

#define UE_API MUTABLERUNTIME_API

namespace UE::Mutable::Private
{

	uint32 BufferSizeSerialize(const FPrimitiveExpr& InValue)
	{
		// Start with the number of Nodes + number of Primitives.
		uint32 Result = sizeof(int32) + sizeof(int32);

		for (const FPrimitiveExpr::FOpTreeNode& Node : InValue.OpTree)
		{
			Result += sizeof(Node.NumOperants) + sizeof(Node.OpTypeOrPrimitive);

			if (!IsPrimitiveNode(Node))
			{
				Result += Node.NumOperants*sizeof(*Node.Operants);
			}
			else
			{
				// Primitive Nodes use one operant slot for the primitive.
				Result += sizeof(*Node.Operants);
			
				switch (Node.OpTypeOrPrimitive.PrimitiveType)
				{
					case FPrimitiveExpr::EPrimitiveType::Plane:
					{
						Result += sizeof(FPrimitiveExpr::FPlane::Position);
						Result += sizeof(FPrimitiveExpr::FPlane::Normal);
						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Sphere:
					{
						Result += sizeof(FPrimitiveExpr::FSphere::Position);
						Result += sizeof(FPrimitiveExpr::FSphere::Radius);
						break;
					}
					case FPrimitiveExpr::EPrimitiveType::OrientedBox:
					{
						Result += sizeof(FPrimitiveExpr::FOrientedBox::Transform);
						Result += sizeof(FPrimitiveExpr::FOrientedBox::Radius);
						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Capsule:
					{
						Result += sizeof(FPrimitiveExpr::FCapsule::Transform);
						Result += sizeof(FPrimitiveExpr::FCapsule::HalfHeight);
						Result += sizeof(FPrimitiveExpr::FCapsule::Radius);
						break;
					}
					default:
					{
						unimplemented();
						break;
					}
				};
			}
		}

		return Result;
	}

	
	void BufferSerialize(TArrayView<uint8> OutBuffer, const FPrimitiveExpr& InValue)
	{
		// TODO: Use a generic reader

		checkSlow(OutBuffer.Num() >= static_cast<int32>(BufferSizeSerialize(InValue)));

		uint8* Buffer = OutBuffer.GetData();

		int32 NumNodes = InValue.OpTree.Num();
		int32 NumPrimitives = InValue.Primitives.Num();

		FMemory::Memcpy(Buffer, &NumNodes, sizeof(int32));
		Buffer += sizeof(int32);

		FMemory::Memcpy(Buffer, &NumPrimitives, sizeof(int32));
		Buffer += sizeof(int32);

		for (const FPrimitiveExpr::FOpTreeNode& Node : InValue.OpTree)
		{
			static_assert(sizeof(FPrimitiveExpr::EOpType) == sizeof(FPrimitiveExpr::EPrimitiveType)); 
			static_assert(sizeof(FPrimitiveExpr::EOpType) == sizeof(Node.OpTypeOrPrimitive)); 

			FMemory::Memcpy(Buffer, &Node.NumOperants, sizeof(Node.NumOperants));
			Buffer += sizeof(Node.NumOperants);

			FMemory::Memcpy(Buffer, &Node.OpTypeOrPrimitive, sizeof(Node.OpTypeOrPrimitive));
			Buffer += sizeof(Node.OpTypeOrPrimitive);

			if (!IsPrimitiveNode(Node))
			{
				FMemory::Memcpy(Buffer, Node.Operants, sizeof(*Node.Operants) * Node.NumOperants);
				Buffer += sizeof(*Node.Operants) * Node.NumOperants;
			}
			else
			{
				FMemory::Memcpy(Buffer, Node.Operants, sizeof(*Node.Operants));
				Buffer += sizeof(*Node.Operants);

				switch (Node.OpTypeOrPrimitive.PrimitiveType)
				{
					case FPrimitiveExpr::EPrimitiveType::Plane:
					{
						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Plane.Position, sizeof(FPrimitiveExpr::FPlane::Position));
						Buffer += sizeof(FPrimitiveExpr::FPlane::Position);

						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Plane.Normal, sizeof(FPrimitiveExpr::FPlane::Normal));
						Buffer += sizeof(FPrimitiveExpr::FPlane::Normal);

						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Sphere:
					{
						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Sphere.Position, sizeof(FPrimitiveExpr::FSphere::Position));
						Buffer += sizeof(FPrimitiveExpr::FSphere::Position);

						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Sphere.Radius, sizeof(FPrimitiveExpr::FSphere::Radius));
						Buffer += sizeof(FPrimitiveExpr::FSphere::Radius);

						break;
					}
					case FPrimitiveExpr::EPrimitiveType::OrientedBox:
					{
						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].OrientedBox.Transform, sizeof(FPrimitiveExpr::FOrientedBox::Transform));
						Buffer += sizeof(FPrimitiveExpr::FOrientedBox::Transform);

						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].OrientedBox.Radius, sizeof(FPrimitiveExpr::FOrientedBox::Radius));
						Buffer += sizeof(FPrimitiveExpr::FOrientedBox::Radius);

						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Capsule:
					{
						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Capsule.Transform, sizeof(FPrimitiveExpr::FCapsule::Transform));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::Transform);

						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Capsule.HalfHeight, sizeof(FPrimitiveExpr::FCapsule::HalfHeight));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::HalfHeight);

						FMemory::Memcpy(Buffer, &InValue.Primitives[*Node.Operants].Capsule.Radius, sizeof(FPrimitiveExpr::FCapsule::Radius));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::Radius);

						break;
					}
					default:
					{
						unimplemented();
						break;
					}
				};
			}
		}
	}

	void BufferUnserialize(const TArrayView<uint8> InBuffer, FPrimitiveExpr& OutValue)
	{
		// TODO: Use a generic writer
	
		int32 NumNodes;
		int32 NumPrimitives;

		const uint8* Buffer = InBuffer.GetData();

		FMemory::Memcpy(&NumNodes, Buffer, sizeof(int32));
		Buffer += sizeof(int32);

		FMemory::Memcpy(&NumPrimitives, Buffer, sizeof(int32));
		Buffer += sizeof(int32);

		OutValue.OpTree.SetNumUninitialized(NumNodes);
		OutValue.Primitives.SetNumUninitialized(NumPrimitives);

		for (FPrimitiveExpr::FOpTreeNode& Node : OutValue.OpTree)
		{
			FMemory::Memcpy(&Node.NumOperants, Buffer, sizeof(Node.NumOperants));
			Buffer += sizeof(Node.NumOperants);

			FMemory::Memcpy(&Node.OpTypeOrPrimitive, Buffer, sizeof(Node.OpTypeOrPrimitive));
			Buffer += sizeof(Node.OpTypeOrPrimitive);

			if (!IsPrimitiveNode(Node))
			{
				FMemory::Memcpy(&Node.Operants, Buffer, sizeof(*Node.Operants) * Node.NumOperants);
				Buffer += sizeof(*Node.Operants) * Node.NumOperants;
			}
			else
			{
				FMemory::Memcpy(&Node.Operants, Buffer, sizeof(*Node.Operants));
				Buffer += sizeof(*Node.Operants);
	
				switch (Node.OpTypeOrPrimitive.PrimitiveType)
				{
					case FPrimitiveExpr::EPrimitiveType::Plane:
					{
						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Plane.Position, Buffer, sizeof(FPrimitiveExpr::FPlane::Position));
						Buffer += sizeof(FPrimitiveExpr::FPlane::Position);

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Plane.Normal, Buffer, sizeof(FPrimitiveExpr::FPlane::Normal));
						Buffer += sizeof(FPrimitiveExpr::FPlane::Normal);
						
						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Sphere:
					{
						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Sphere.Position, Buffer, sizeof(FPrimitiveExpr::FSphere::Position));
						Buffer += sizeof(FPrimitiveExpr::FSphere::Position);

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Sphere.Radius, Buffer, sizeof(FPrimitiveExpr::FSphere::Radius));
						Buffer += sizeof(FPrimitiveExpr::FSphere::Radius);

						break;
					}
					case FPrimitiveExpr::EPrimitiveType::OrientedBox:
					{
						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].OrientedBox.Transform, Buffer, sizeof(FPrimitiveExpr::FOrientedBox::Transform));
						Buffer += sizeof(FPrimitiveExpr::FOrientedBox::Transform);

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].OrientedBox.Radius, Buffer, sizeof(FPrimitiveExpr::FOrientedBox::Radius));
						Buffer += sizeof(FPrimitiveExpr::FOrientedBox::Radius);

						break;
					}
					case FPrimitiveExpr::EPrimitiveType::Capsule:
					{

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Capsule.Transform, Buffer, sizeof(FPrimitiveExpr::FCapsule::Transform));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::Transform);

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Capsule.HalfHeight, Buffer, sizeof(FPrimitiveExpr::FCapsule::Radius));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::HalfHeight);

						FMemory::Memcpy(&OutValue.Primitives[*Node.Operants].Capsule.Radius, Buffer, sizeof(FPrimitiveExpr::FCapsule::Radius));
						Buffer += sizeof(FPrimitiveExpr::FCapsule::Radius);

						break;
					}
					default:
					{
						unimplemented();
						break;
					}
				};
			}
		}
	}

	uint32 ComputeHash(const FPrimitiveExpr& Value)
	{
		TArray<uint8, TInlineAllocator<256>> Buffer;

		int32 BufferSize = BufferSizeSerialize(Value);
		Buffer.SetNumUninitialized(BufferSize);

		BufferSerialize(Buffer, Value);

		FXxHash64 Hash = FXxHash64::HashBuffer(Buffer.GetData(), Buffer.Num());

		return uint32(Hash.Hash);
	}

	bool EqualCompare(const FPrimitiveExpr& A, const FPrimitiveExpr& B)
	{
		int32 BufferSizeA = BufferSizeSerialize(A);
		int32 BufferSizeB = BufferSizeSerialize(B);
	
		if (BufferSizeA != BufferSizeB)
		{
			return false;
		}

		TArray<uint8, TInlineAllocator<256>> BufferA;
		TArray<uint8, TInlineAllocator<256>> BufferB;

		BufferA.SetNumUninitialized(BufferSizeA);
		BufferB.SetNumUninitialized(BufferSizeB);

		BufferSerialize(BufferA, A);
		BufferSerialize(BufferB, B);

		return FMemory::Memcmp(BufferA.GetData(), BufferB.GetData(), BufferA.Num()) == 0;
	}

	FPrimitiveExpr MakeEmpty()
	{
		FPrimitiveExpr Result;
		
		Result.OpTree.Add(FPrimitiveExpr::FOpTreeNode 
		{
			.NumOperants = 0,
			.OpTypeOrPrimitive { .PrimitiveType = FPrimitiveExpr::EPrimitiveType::Sphere },
			.Operants = {0},
		});

		Result.Primitives.Add(FPrimitiveExpr::FPrimitiveUnion
		{
			.Sphere = FPrimitiveExpr::FSphere { .Position = FVector3f::ZeroVector, .Radius = 0.0f },
		});

		return Result;
	}
}




#undef UE_API
