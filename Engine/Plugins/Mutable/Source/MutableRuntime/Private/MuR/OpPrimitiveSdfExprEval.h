// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/BitArray.h"
#include "Misc/NotNull.h"

namespace UE::Mutable::Private
{
	class FMesh;
	struct FPrimitiveExpr;

	struct FCompiledPrimitiveSdfExpr
	{
		uint8 NumRegisters   = 0;
		uint8 ResultRegister = 0;
		uint32 EvalCost      = 0;

		TArray<uint8> ByteCode;
	};

	void CompilePrimitiveExprForSdfEvaluation(FCompiledPrimitiveSdfExpr& OutCompiledSdfExpr, const FPrimitiveExpr& InPrimitive);
	void MeshClipClassifyVerticesWithSdfEvaluation(TBitArray<>& OutResult, TNotNull<const FMesh*> Mesh, const FCompiledPrimitiveSdfExpr& SdfExpr);

}
