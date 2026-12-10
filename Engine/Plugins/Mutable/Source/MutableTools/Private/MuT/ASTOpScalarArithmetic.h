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
	class ASTOpScalarArithmetic final : public ASTOp
	{
	public:

		ASTChild A;
		ASTChild B;
		uint16 Operation=0;

	public:

		ASTOpScalarArithmetic();
		ASTOpScalarArithmetic(const ASTOpScalarArithmetic&) = delete;
		~ASTOpScalarArithmetic();

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::SC_ARITHMETIC; }
		virtual uint32 Hash() const override;
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
	};


}

