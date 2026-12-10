// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAnimClassLink.h"

#include "Misc/AssertionMacros.h"
#include "MuR/Model.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpAnimClassLink::ASTOpAnimClassLink()
		: BaseAnimClass(this)
		, AddedAnimClass(this)
	{
	}

	ASTOpAnimClassLink::~ASTOpAnimClassLink()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	void ASTOpAnimClassLink::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(BaseAnimClass);
		Func(AddedAnimClass);
	}


	bool ASTOpAnimClassLink::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAnimClassLink* Other = static_cast<const ASTOpAnimClassLink*>(&OtherUntyped);

			return Tag == Other->Tag &&
				BaseAnimClass == Other->BaseAnimClass &&
				AddedAnimClass == Other->AddedAnimClass;
		}

		return false;
	}


	UE::Mutable::Private::Ptr<ASTOp> ASTOpAnimClassLink::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAnimClassLink> Result = new ASTOpAnimClassLink();

		Result->Tag = Tag;
		Result->BaseAnimClass = MapChild(BaseAnimClass.child());
		Result->AddedAnimClass = MapChild(AddedAnimClass.child());

		return Result;
	}


	EOpType ASTOpAnimClassLink::GetOpType() const
	{
		return EOpType::AC_LINK;
	}


	uint32 ASTOpAnimClassLink::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Tag));
		Result = HashCombineFast(Result, GetTypeHash(BaseAnimClass));
		Result = HashCombineFast(Result, GetTypeHash(AddedAnimClass));

		return Result;
	}


	void ASTOpAnimClassLink::Assert()
	{
		ASTOp::Assert();
	}


	void ASTOpAnimClassLink::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FAnimClassLinkArgs Args;
			FMemory::Memzero(Args);

			Args.Tag = Program.AddConstant(Tag);

			if (BaseAnimClass)
			{
				Args.BaseAnimClass = BaseAnimClass->LinkedAddress;
			}

			if (AddedAnimClass)
			{
				Args.AddedAnimClass = AddedAnimClass->LinkedAddress;
			}

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FSourceDataDescriptor ASTOpAnimClassLink::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (BaseAnimClass)
		{
			return BaseAnimClass->GetSourceDataDescriptor(Context);
		}

		return {};
	}
}
