// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpPrimitiveExprBuild.h"

namespace UE::Mutable::Private
{
	void BuildPrimitiveExpr(FPrimitiveExpr& OutResult, FPrimitiveExpr::EOpType OpType, TConstArrayView<TNotNull<const FPrimitiveExpr*>> Operants)
	{
		check(Operants.Num() > 0 && Operants.Num() <= 2);

		int32 NumNodes      = 0;
		int32 NumPrimitives = 0;

		for (int32 OpIndex = 0; OpIndex < Operants.Num(); ++OpIndex)
		{
			NumNodes      += Operants[OpIndex]->OpTree.Num();
			NumPrimitives += Operants[OpIndex]->Primitives.Num();
		}

		OutResult.OpTree.Empty(NumNodes + 1);
		OutResult.Primitives.Empty(NumPrimitives);

		// Add the new Op at the root, append the operants and fixup opernants indices.
		OutResult.OpTree.Emplace(FPrimitiveExpr::FOpTreeNode
		{
			.NumOperants       = static_cast<uint8>(Operants.Num()), 
			.OpTypeOrPrimitive = { .OpType = OpType },
			.Operants          = { 1, Operants[0]->OpTree.Num() + 1 },
		});

		int32 OperantIndexFixupOffset   = 1;
		int32 PrimitiveIndexFixupOffset = 0;

		for (int32 OpIndex = 0; OpIndex < Operants.Num(); ++OpIndex)
		{
			int32 OperantRangeBegin = OutResult.OpTree.Num();
			OutResult.OpTree.Append(Operants[OpIndex]->OpTree);
			int32 OperantRangeEnd   = OutResult.OpTree.Num();
	
			int32 PrimitiveRangeBegin = OutResult.Primitives.Num();
			OutResult.Primitives.Append(Operants[OpIndex]->Primitives);
			int32 PrimitiveRangeEnd   = OutResult.Primitives.Num();

			for (int32 NodeIndex = OperantRangeBegin; NodeIndex < OperantRangeEnd; ++NodeIndex)
			{
				if (IsPrimitiveNode(OutResult.OpTree[NodeIndex]))
				{
					OutResult.OpTree[NodeIndex].Operants[0] += PrimitiveIndexFixupOffset;
				}
				else
				{
					for (int32 SubOpIndex = 0; SubOpIndex < OutResult.OpTree[NodeIndex].NumOperants; ++SubOpIndex)
					{
						OutResult.OpTree[NodeIndex].Operants[SubOpIndex] += OperantIndexFixupOffset;
					}
				}
			}

			OperantIndexFixupOffset   += OperantRangeEnd - OperantRangeBegin;
			PrimitiveIndexFixupOffset += PrimitiveRangeEnd - PrimitiveRangeBegin; 
		}
	}
}
