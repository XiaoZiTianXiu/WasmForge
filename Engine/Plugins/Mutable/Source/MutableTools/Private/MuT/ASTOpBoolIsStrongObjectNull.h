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

	/** Bool op that is true when its strong object op is null. */
	class ASTOpBoolIsStrongObjectNull final : public ASTOp
	{
	public:
		/** Strong object op checked for null. */
		ASTChild Object;
		
		ASTOpBoolIsStrongObjectNull();
		ASTOpBoolIsStrongObjectNull(const ASTOpBoolIsStrongObjectNull&) = delete;
		~ASTOpBoolIsStrongObjectNull();

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::BO_IS_STRONGOBJECT_NULL; }
		virtual uint32 Hash() const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
        virtual void ForEachChild( const TFunctionRef<void(ASTChild&)> Func) override;
		virtual FBoolEvalResult EvaluateBool(ASTOpList& Facts, FEvaluateBoolCache*) const override;

	protected:
		virtual bool IsEqual(const ASTOp&) const override;

	private:
		virtual void Link(FProgram&, FLinkerOptions*) override;
		
	};


}

