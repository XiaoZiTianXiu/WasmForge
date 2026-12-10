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

	/** Add metadata to a mesh. */
	class ASTOpMeshAddMetadata final : public ASTOp
	{
	public:

		/** Source mesh to add metadata to. */
		ASTChild Source;

		TArray<PASSTHROUGH_ID> AssetUserDataIds;

		/** SkeletonId to add. */
		PASSTHROUGH_ID SkeletonId = PASSTHROUGH_ID_INVALID;

		TArray<FString> RealTimeMorphNames;

		/** Bone Pose priority when merging two meshes. */
		int8 BonePosePriority = 0;

		/** Socket priority when merging two meshes. */
		int8 SocketPriority = 0;

		/** Array of sockets. */
		TArray<FMeshSocket> Sockets;

		/** PhysicsAsset to add */
		PASSTHROUGH_ID PhysicsAssetId = PASSTHROUGH_ID_INVALID;

		ASTOpMeshAddMetadata();
		ASTOpMeshAddMetadata(const ASTOpMeshAddMetadata&) = delete;
		virtual ~ASTOpMeshAddMetadata() override;

		// ASTOp interface
		virtual EOpType GetOpType() const override { return EOpType::ME_ADDMETADATA; }
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions*) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
	};

}

