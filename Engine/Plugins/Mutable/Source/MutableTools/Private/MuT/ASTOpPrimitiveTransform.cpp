// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpPrimitiveTransform.h"

#include "MuR/Model.h"

namespace UE::Mutable::Private
{
	ASTOpPrimitiveTransform::ASTOpPrimitiveTransform()
		: Source(this)
		, Matrix(this)
	{
	}


	ASTOpPrimitiveTransform::~ASTOpPrimitiveTransform()
	{
		// Explicit call needed to avoid recursive destruction.
		ASTOp::RemoveChildren();
	}


	uint32 ASTOpPrimitiveTransform::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		Result = HashCombineFast(Result, GetTypeHash(Source));
		Result = HashCombineFast(Result, GetTypeHash(Matrix));
		return Result;
	}


	bool ASTOpPrimitiveTransform::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpPrimitiveTransform& Other = static_cast<const ASTOpPrimitiveTransform&>(OtherUntyped);
			return Source == Other.Source && Matrix == Other.Matrix;
		}
		return false;
	}


	Ptr<ASTOp> ASTOpPrimitiveTransform::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpPrimitiveTransform> New = new ASTOpPrimitiveTransform();
		New->Source = MapChild(Source.child());
		New->Matrix = MapChild(Matrix.child());

		return New;
	}


	void ASTOpPrimitiveTransform::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
		Func(Matrix);
	}


	void ASTOpPrimitiveTransform::Link(FProgram& Program, FLinkerOptions*)
	{
		if (!LinkedAddress)
		{
			FOperation::FPrimitiveExprTransformArgs Args;
			FMemory::Memzero(Args);

			if (Source)
			{
				Args.Source = Source->LinkedAddress;
			}
			if (Matrix)
			{
				Args.Matrix = Matrix->LinkedAddress;
			}

			++Program.NumOps;

			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}
}
