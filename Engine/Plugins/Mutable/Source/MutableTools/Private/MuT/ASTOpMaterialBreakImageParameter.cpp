// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpMaterialBreakImageParameter.h"

#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpImageFromMaterialParameter::ASTOpImageFromMaterialParameter()
		: MaterialObject(this)
	{
	}

	ASTOpImageFromMaterialParameter::~ASTOpImageFromMaterialParameter()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	void ASTOpImageFromMaterialParameter::ForEachChild(const TFunctionRef<void(ASTChild&)> f)
	{
		f(MaterialObject);
	}


	bool ASTOpImageFromMaterialParameter::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpImageFromMaterialParameter* Other = static_cast<const ASTOpImageFromMaterialParameter*>(&OtherUntyped);
			return MaterialObject == Other->MaterialObject &&
				ParameterKey == Other->ParameterKey;
		}
		return false;
	}


	UE::Mutable::Private::Ptr<ASTOp> ASTOpImageFromMaterialParameter::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpImageFromMaterialParameter> Result = new ASTOpImageFromMaterialParameter();
		Result->ParameterKey = ParameterKey;
		Result->MaterialObject = MapChild(MaterialObject.child());

		return Result;
	}


	EOpType ASTOpImageFromMaterialParameter::GetOpType() const
	{ 
		return EOpType::IM_PARAMETER_FROM_MATERIAL;
	}


	uint32 ASTOpImageFromMaterialParameter::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(ParameterKey));
		Result = HashCombineFast(Result, GetTypeHash(MaterialObject));

		return Result;
	}


	void ASTOpImageFromMaterialParameter::Assert()
	{
		ASTOp::Assert();
	}


	void ASTOpImageFromMaterialParameter::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::MaterialBreakImageParameterArgs Args;
			FMemory::Memzero(Args);

			if (MaterialObject)
			{
				Args.MaterialObject = MaterialObject->LinkedAddress;
			}
			
			Args.ParameterName = Program.AddConstant(ParameterKey.ParameterName);
			Args.LayerIndex = ParameterKey.LayerIndex;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FImageDesc ASTOpImageFromMaterialParameter::GetImageDesc(bool, FGetImageDescContext*) const
	{
		check(GetOpType() == EOpType::IM_PARAMETER_FROM_MATERIAL);
		return FImageDesc();
	}
}
