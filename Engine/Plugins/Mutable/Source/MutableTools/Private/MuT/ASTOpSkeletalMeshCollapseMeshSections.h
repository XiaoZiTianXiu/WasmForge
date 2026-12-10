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

	/** Merge the sections of a Skeletal Mesh that use the same material. */
	class ASTOpSkeletalMeshCollapseMeshSections final : public ASTOp
	{
	public:
		/** Skeletal Mesh whose sections are merged. */
		ASTChild Source;

	public:

		ASTOpSkeletalMeshCollapseMeshSections();
		ASTOpSkeletalMeshCollapseMeshSections(const ASTOpSkeletalMeshCollapseMeshSections&) = delete;
		virtual ~ASTOpSkeletalMeshCollapseMeshSections() override;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::SK_COLLAPSEMESHSECTIONS; }
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
		virtual EClosedMeshTest IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const override;
	};
}
