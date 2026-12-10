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

	/** */
	class ASTOpBoolEqualIntConst final : public ASTOp
	{
	public:

		ASTChild Value;
		int32 Constant=0;

	public:

		ASTOpBoolEqualIntConst();
		ASTOpBoolEqualIntConst(const ASTOpBoolEqualIntConst&) = delete;
		virtual ~ASTOpBoolEqualIntConst() override;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::BO_EQUAL_INT_CONST; }
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& otherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef mapChild) const override;
		virtual void Link(FProgram& program, FLinkerOptions*) override;
		virtual FBoolEvalResult EvaluateBool(ASTOpList& Facts, FEvaluateBoolCache*) const override;
	};

}

