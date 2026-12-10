// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Image.h"
#include "MuR/Operations.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
	struct FProgram;

	class ASTOpImageToMutable final : public ASTOp
	{
	public:
		/** Loaded engine texture to turn into an image. */
		ASTChild Object;

		/** If true the image only references the object, without pulling in its pixel data. */
		bool bAsPassthrough = false;

		/** Descriptor of the image that will be built. Only meaningful when not passthrough. */
		FImageDesc ImageDescriptor;

		ASTOpImageToMutable();
		ASTOpImageToMutable(const ASTOpImageToMutable&) = delete;
		virtual ~ASTOpImageToMutable() override;

		// ASTOp interface.
		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef ) const override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
		virtual FImageDesc GetImageDesc(bool, FGetImageDescContext*) const override;
	};
}
