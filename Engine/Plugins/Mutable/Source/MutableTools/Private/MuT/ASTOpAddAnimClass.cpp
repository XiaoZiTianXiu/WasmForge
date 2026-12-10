// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAddAnimClass.h"

#include "HAL/PlatformMath.h"
#include "MuR/Model.h"
#include "MuT/CodeOptimiser.h"


namespace UE::Mutable::Private
{
	ASTOpAddAnimClass::ASTOpAddAnimClass() :
		Instance(this),
		AnimClass(this)
	{
	}


	ASTOpAddAnimClass::~ASTOpAddAnimClass()
	{
		RemoveChildren();
	}


	EOpType ASTOpAddAnimClass::GetOpType() const
	{
		return Type;
	}


	bool ASTOpAddAnimClass::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAddAnimClass* Other = static_cast<const ASTOpAddAnimClass*>(&OtherUntyped);
			return Instance == Other->Instance && AnimClass == Other->AnimClass;
		}

		return false;
	}


	uint32 ASTOpAddAnimClass::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Instance));
		Result = HashCombineFast(Result, GetTypeHash(AnimClass));

		return Result;
	}


	Ptr<ASTOp> ASTOpAddAnimClass::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAddAnimClass> New = new ASTOpAddAnimClass();

		New->Type = Type;
		New->Instance = MapChild(Instance.child());
		New->AnimClass = MapChild(AnimClass.child());

		return New;
	}


	void ASTOpAddAnimClass::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Instance);
		Func(AnimClass);
	}


	void ASTOpAddAnimClass::Link(FProgram& Program, FLinkerOptions*)
	{
		if (LinkedAddress)
		{
			return;
		}

		FOperation::InstanceAddArgs Args;
		FMemory::Memzero(Args);

		if (Instance)
		{
			Args.instance = Instance->LinkedAddress;
		}

		if (AnimClass)
		{
			Args.value = AnimClass->LinkedAddress;

			SubtreeResourceRelevantParametersVisitorAST Visitor;
			Visitor.Run(AnimClass.child());

			TArray<uint16> Params;
			for (const FString& ParameterName : Visitor.Parameters)
			{
				for (int32 Index = 0; Index < Program.Parameters.Num(); ++Index)
				{
					const FParameterDesc& ParameterDesc = Program.Parameters[Index];
					if (ParameterDesc.Name == ParameterName)
					{
						Params.Add(static_cast<uint16>(Index));
						break;
					}
				}
			}

			Params.Sort();

			int32 It = Program.ParameterLists.Find(Params);

			if (It != INDEX_NONE)
			{
				Program.RelevantParameterList.Add(AnimClass->LinkedAddress, It);
			}
			else
			{
				Program.RelevantParameterList.Add(AnimClass->LinkedAddress, Program.ParameterLists.Num());
				Program.ParameterLists.Add(Params);
			}
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
