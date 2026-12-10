// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpPrimitiveBuildExpr.h"

#include "MuR/Model.h"

namespace UE::Mutable::Private
{

	ASTOpPrimitiveBuildExpr::ASTOpPrimitiveBuildExpr()
	{
	}


	ASTOpPrimitiveBuildExpr::~ASTOpPrimitiveBuildExpr()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpPrimitiveBuildExpr::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpPrimitiveBuildExpr* Other = static_cast<const ASTOpPrimitiveBuildExpr*>(&OtherUntyped);
	
			bool bEqual = Other->OperationType == OperationType;
			bEqual &= Other->Operants.Num() == Operants.Num();
	
			for (int32 I = 0; bEqual && I < Operants.Num(); ++I)
			{
				bEqual &= Other->Operants[I] == Operants[I];
			}

			return bEqual;
		}

		return false;
	}


	uint32 ASTOpPrimitiveBuildExpr::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(OperationType));

		for (const ASTChild& Operant : Operants)
		{
			Result = HashCombineFast(Result, GetTypeHash(Operant));
		}
		
		return Result;
	}


	Ptr<ASTOp> ASTOpPrimitiveBuildExpr::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpPrimitiveBuildExpr> New = new ASTOpPrimitiveBuildExpr();

		New->OperationType = OperationType;

		for (const ASTChild& Operant : Operants)
		{
			New->Operants.Emplace(New, MapChild(Operant.child()));
		}

		New->FaceCullStrategy = FaceCullStrategy;
		return New;
	}


	void ASTOpPrimitiveBuildExpr::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		for (ASTChild& Operant : Operants)
		{
			Func(Operant);
		}
	}


	void ASTOpPrimitiveBuildExpr::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			
			AppendCode(Program.ByteCode, GetOpType());
			
			FOperation::FPrimitiveExprBuildArgs Args;
			FMemory::Memzero(Args);

			Args.OpType = static_cast<uint8>(OperationType);

			check(Operants.Num() < std::numeric_limits<uint8>::max());
			Args.NumOperants = static_cast<uint8>(Operants.Num());

			AppendCode(Program.ByteCode, Args);

			for (const ASTChild& Operant : Operants)
			{
				// Keep empty operants, this simplifies runtime checks by injecting empty primitives
				// for those cases.
				FOperation::ADDRESS OperantAddress = Operant ? Operant->LinkedAddress : 0;	
				AppendCode(Program.ByteCode, OperantAddress); 
			}
		}
	}
}
