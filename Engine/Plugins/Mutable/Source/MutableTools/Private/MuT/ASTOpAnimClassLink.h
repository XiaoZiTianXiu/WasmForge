// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/AST.h"

namespace UE::Mutable::Private
{
	/** Links one Added Anim Class onto a Base Anim Class under a tag (UAnimInstance::LinkAnimGraphByTag).
	 *  A node with several tags is generated as a chain of these ops. */
	class ASTOpAnimClassLink final : public ASTOp
	{
	public:

		/** Tag the Added Anim Class is linked under. */
		FName Tag;

		/** Base Anim Class to link onto (the running result of the chain). */
		ASTChild BaseAnimClass;

		/** Anim Class to link under Tag. */
		ASTChild AddedAnimClass;

	public:

		ASTOpAnimClassLink();
		ASTOpAnimClassLink(const ASTOpAnimClassLink&) = delete;
		~ASTOpAnimClassLink() override;

		// ASTOp interface.
		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
		virtual void Assert() override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
	};
}
