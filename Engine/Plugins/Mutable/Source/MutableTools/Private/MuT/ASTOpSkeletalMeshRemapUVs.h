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

	/** Remap the texture coordinates channels of a SkeletalMesh. */
	class ASTOpSkeletalMeshRemapUVs final : public ASTOp
	{
	public:
		/** Skeletal Mesh to modify. */
		ASTChild Source;

		/** Source texture coordinates channel of every target channel, or MUTABLE_REMAP_UVS_NONE to set it to zero. */
		int8 UVSources[MUTABLE_MAX_UV_CHANNELS] = { 0, 1, 2, 3 };

	public:
		ASTOpSkeletalMeshRemapUVs();
		ASTOpSkeletalMeshRemapUVs(const ASTOpSkeletalMeshRemapUVs&) = delete;
		virtual ~ASTOpSkeletalMeshRemapUVs() override;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::SK_REMAPUVS; }
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
		virtual EClosedMeshTest IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const override;
	};
}
