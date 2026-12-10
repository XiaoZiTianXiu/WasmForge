// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
struct FProgram;


//---------------------------------------------------------------------------------------------
//!
//---------------------------------------------------------------------------------------------
class ASTOpConstantMatrix final : public ASTOp
{
public:

	//!
	FMatrix44f value;

public:

	ASTOpConstantMatrix(FMatrix44f value = FMatrix44f::Identity);

	EOpType GetOpType() const override { return EOpType::MA_CONSTANT; }
	uint32 Hash() const override;
	void ForEachChild(const TFunctionRef<void(ASTChild&)>) override {}
	bool IsEqual(const ASTOp& otherUntyped) const override;
	Ptr<ASTOp> Clone(MapChildFuncRef mapChild) const override;
	void Link(FProgram& program, FLinkerOptions* Options) override;
};

}
