// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"
#include "MuR/PrimitiveExpr.h"

namespace UE::Mutable::Private
{
struct FProgram;


class ASTOpConstantPrimitive final : public ASTOp
{
public:

	FPrimitiveExpr Value;

public:

	ASTOpConstantPrimitive();

	EOpType GetOpType() const override { return EOpType::PE_CONSTANT; }
	uint32 Hash() const override;
	void ForEachChild(const TFunctionRef<void(ASTChild&)>) override {}
	bool IsEqual(const ASTOp& OtherUntyped) const override;
	Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
	void Link(FProgram& Program, FLinkerOptions* Options) override;
};

}
