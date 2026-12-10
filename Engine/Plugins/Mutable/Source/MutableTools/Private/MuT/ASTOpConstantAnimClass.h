// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Operations.h"
#include "MuR/PassthroughObject.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/AST.h"

namespace UE::Mutable::Private
{
	struct FProgram;

	/** A constant passthrough Anim Class. */
	class ASTOpConstantAnimClass final : public ASTOp
	{
	public:

		/** Passthrough Id of the Anim Class (a UAnimInstance subclass). */
		PASSTHROUGH_ID AnimClassId = PASSTHROUGH_ID_INVALID;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::AC_CONSTANT; }
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override {}
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
		virtual uint32 Hash() const override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
	};
}
