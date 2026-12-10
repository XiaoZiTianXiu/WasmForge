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

	/**
	 * Restrict the range of LODs generated for a Skeletal Mesh. The clamp is applied by narrowing the
	 * LOD range requested to the source operation, so the LODs left outside of the range are never built.
	 */
	class ASTOpSkeletalMeshClampLODs final : public ASTOp
	{
	public:
		/** Skeletal Mesh whose LOD range is clamped. */
		ASTChild Source;

		/** First LOD index of the resulting range. It is included in it. */
		uint8 MinLODIndex = 0;

		/** Last LOD index of the resulting range. It is included in it. */
		uint8 MaxLODIndex = MUTABLE_MAX_LOD_INDEX;

	public:

		ASTOpSkeletalMeshClampLODs();
		ASTOpSkeletalMeshClampLODs(const ASTOpSkeletalMeshClampLODs&) = delete;
		virtual ~ASTOpSkeletalMeshClampLODs() override;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::SK_CLAMPLODS; }
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
		virtual EClosedMeshTest IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const override;
	};
}
