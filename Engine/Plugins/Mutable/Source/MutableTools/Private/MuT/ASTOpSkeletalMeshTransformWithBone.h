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


	//---------------------------------------------------------------------------------------------
	//!
	//---------------------------------------------------------------------------------------------
	class ASTOpSkeletalMeshTransformWithBone final : public ASTOp
	{
	public:
		ASTChild SourceSkeletalMesh;
		ASTChild Matrix;
		FName BoneName = NAME_None;
		float ThresholdFactor = 0.05f;

		/** If true, the transform is also applied to the bone poses of the affected bones. */
		bool bTransformBonePose = false;

		ASTOpSkeletalMeshTransformWithBone();
		ASTOpSkeletalMeshTransformWithBone(const ASTOpSkeletalMeshTransformWithBone&) = delete;
		virtual ~ASTOpSkeletalMeshTransformWithBone() override;

		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual bool IsEqual(const ASTOp& otherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef mapChild) const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual void Link(FProgram& program, FLinkerOptions* Options) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
	};
}

