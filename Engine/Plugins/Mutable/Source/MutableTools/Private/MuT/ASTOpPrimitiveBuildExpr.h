// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/PrimitiveExpr.h"
#include "MuR/Operations.h"
#include "MuR/Types.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
	struct FProgram;

	/** */
	class ASTOpPrimitiveBuildExpr final : public ASTOp
	{
	public:

		FPrimitiveExpr::EOpType OperationType = FPrimitiveExpr::EOpType::Union;
		TArray<ASTChild> Operants;

		EFaceCullStrategy FaceCullStrategy = EFaceCullStrategy::AllVerticesCulled;
		
	public:

		ASTOpPrimitiveBuildExpr();
		ASTOpPrimitiveBuildExpr(const ASTOpPrimitiveBuildExpr&) = delete;
		~ASTOpPrimitiveBuildExpr();

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::PE_BUILDEXPR; }
		virtual uint32 Hash() const override;
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
	};


}

