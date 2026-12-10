// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpImageToMutable.h"

#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	ASTOpImageToMutable::ASTOpImageToMutable() :
		Object(this)
	{
	}


	ASTOpImageToMutable::~ASTOpImageToMutable()
	{
		// Explicit call needed to avoid recursive destruction
		RemoveChildren();
	}


	void ASTOpImageToMutable::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Object);
	}


	bool ASTOpImageToMutable::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpImageToMutable* Other = static_cast<const ASTOpImageToMutable*>(&OtherUntyped);
			return Object == Other->Object &&
				bAsPassthrough == Other->bAsPassthrough &&
				ImageDescriptor == Other->ImageDescriptor;
		}

		return false;
	}


	Ptr<ASTOp> ASTOpImageToMutable::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpImageToMutable> New = new ASTOpImageToMutable();
		New->Object = MapChild(Object.child());
		New->bAsPassthrough = bAsPassthrough;
		New->ImageDescriptor = ImageDescriptor;

		return New;
	}


	EOpType ASTOpImageToMutable::GetOpType() const
	{
		return EOpType::IM_TOMUTABLE;
	}


	uint32 ASTOpImageToMutable::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Object));
		Result = HashCombineFast(Result, ::GetTypeHash(bAsPassthrough));

		return Result;
	}


	void ASTOpImageToMutable::Link(FProgram& Program, FLinkerOptions*)
	{
		if (!LinkedAddress)
		{
			FOperation::FImageConvertArgs Args;
			FMemory::Memzero(Args);

			if (Object)
			{
				Args.Object = Object->LinkedAddress;
			}

			Args.bAsPassthrough = bAsPassthrough ? 1 : 0;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FImageDesc ASTOpImageToMutable::GetImageDesc(bool, FGetImageDescContext* Context) const
	{
		if (bAsPassthrough)
		{
			// A passthrough image carries the engine texture untouched, so nothing about its final
			// format is known at compile time.
			return FImageDesc();
		}

		if (Context)
		{
			Context->bIsFormatFromImageParameter = true;
		}

		return ImageDescriptor;
	}
}
