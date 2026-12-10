// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformMath.h"
#include "MuR/Image.h"
#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
	struct FProgram;

	class ASTOpColorFromScalars final : public ASTOp
	{
	public:

		ASTChild V[MUTABLE_OP_MAX_SWIZZLE_CHANNELS];

	public:

		ASTOpColorFromScalars();
		ASTOpColorFromScalars(const ASTOpColorFromScalars&) = delete;
		~ASTOpColorFromScalars();

		virtual EOpType GetOpType() const override { return EOpType::CO_FROMSCALARS; }
		virtual uint32 Hash() const override;
		virtual bool IsEqual(const ASTOp& otherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef mapChild) const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual void Link(FProgram& program, FLinkerOptions* Options) override;
	};

}

