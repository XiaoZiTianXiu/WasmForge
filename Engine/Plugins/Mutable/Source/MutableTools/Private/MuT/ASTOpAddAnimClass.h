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


	/** Adds an Anim Class (IN_ADDANIMCLASS) or a Post Process Anim Blueprint (IN_ADDPOSTPROCESSANIMCLASS) to an instance component. */
	class ASTOpAddAnimClass final : public ASTOp
	{
	public:
		EOpType Type = EOpType::IN_ADDANIMCLASS;

		ASTChild Instance;
		ASTChild AnimClass;

		ASTOpAddAnimClass();
		ASTOpAddAnimClass(const ASTOpAddAnimClass&) = delete;
		virtual ~ASTOpAddAnimClass() override;

		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)> F) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
	};
}
