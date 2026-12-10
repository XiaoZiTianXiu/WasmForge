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

	class ASTOpSkeletalMeshMerge final : public ASTOp
	{
	public:
		ASTChild BaseMesh;
		ASTChild AddedMesh;

		/** Write the overlay material of the added mesh into its slots that have none, so that its sections keep rendering it. */
		bool bBakeAddedOverlayMaterial = true;
		
		ASTOpSkeletalMeshMerge();
		ASTOpSkeletalMeshMerge(const ASTOpSkeletalMeshMerge&) = delete;
		virtual ~ASTOpSkeletalMeshMerge() override;

		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
		virtual Ptr<ASTOp> OptimiseSemantic(const FModelOptimizationOptions&, int32 Pass) const override;
	};
}

