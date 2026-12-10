// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpMaterialToMutable.h"

#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	ASTOpMaterialToMutable::ASTOpMaterialToMutable() :
		Object(this)
	{
	}


	ASTOpMaterialToMutable::~ASTOpMaterialToMutable()
	{
		// Explicit call needed to avoid recursive destruction
		RemoveChildren();
	}


	void ASTOpMaterialToMutable::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Object);

		for (TPair<FParameterKey, ASTChild>& Element : ImageOperations)
		{
			Func(Element.Value);
		}
	}


	bool ASTOpMaterialToMutable::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpMaterialToMutable* Other = static_cast<const ASTOpMaterialToMutable*>(&OtherUntyped);
			return Object == Other->Object &&
				ImageOperations == Other->ImageOperations;
		}

		return false;
	}


	Ptr<ASTOp> ASTOpMaterialToMutable::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpMaterialToMutable> New = new ASTOpMaterialToMutable();
		New->Object = MapChild(Object.child());

		for (const TPair<FParameterKey, ASTChild>& ImageOperation : ImageOperations)
		{
			New->ImageOperations.Add(ImageOperation.Key, ASTChild(New, MapChild(ImageOperation.Value.child())));
		}

		return New;
	}


	EOpType ASTOpMaterialToMutable::GetOpType() const
	{
		return EOpType::MI_TOMUTABLE;
	}


	uint32 ASTOpMaterialToMutable::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Object));

		return Result;
	}


	void ASTOpMaterialToMutable::Link(FProgram& Program, FLinkerOptions*)
	{
		if (!LinkedAddress)
		{
			FOperation::FMaterialConvertArgs Args;
			FMemory::Memzero(Args);

			if (Object)
			{
				Args.Object = Object->LinkedAddress;
			}

			TArray<FName> ImageParameterNames;
			TArray<FOperation::ADDRESS> ImageParameterOperations;
			ImageParameterNames.Reserve(ImageOperations.Num());
			ImageParameterOperations.Reserve(ImageOperations.Num());
			for (const TPair<FParameterKey, ASTChild>& Element : ImageOperations)
			{
				ImageParameterNames.Add(Element.Key.ParameterName);
				
				FOperation::ADDRESS Operation = Element.Value ? Element.Value->LinkedAddress : 0;
				ImageParameterOperations.Add(Operation);
			}

			Args.ImageParameterNames = Program.AddConstant(ImageParameterNames);
			Args.ImageParameterAddress = Program.AddConstant(ImageParameterOperations);

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);

			// There is a variable number of layer indices, so they trail the fixed arguments in the same order
			// as the name and address constant lists.
			for (const TPair<FParameterKey, ASTChild>& Element : ImageOperations)
			{
				AppendCode(Program.ByteCode, Element.Key.LayerIndex);
			}
		}
	}


	FImageDesc ASTOpMaterialToMutable::GetImageDesc(bool, FGetImageDescContext* Context) const
	{
		FImageDesc Result;

		if (Context)
		{
			if (const ASTChild* Image = ImageOperations.Find(Context->ParameterKey))
			{
				check(Image->Child);
				Result = Image->Child->GetImageDesc();
			}
		}

		return Result;
	}
}
