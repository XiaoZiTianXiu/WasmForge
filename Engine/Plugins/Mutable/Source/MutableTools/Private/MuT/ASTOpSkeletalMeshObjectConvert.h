// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Operations.h"
#include "MuR/PassthroughObject.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
	struct FProgram;
	
	
	class ASTOpSkeletalMeshObjectConvert final : public ASTOp
	{
	public:
		ASTChild SkeletalMesh;

		PASSTHROUGH_ID PhysicsAssetId = PASSTHROUGH_ID_INVALID;
		PASSTHROUGH_ID ShadowPhysicsAssetId = PASSTHROUGH_ID_INVALID;
		PASSTHROUGH_ID LODSettingsId = PASSTHROUGH_ID_INVALID;
		PASSTHROUGH_ID SkeletonId = PASSTHROUGH_ID_INVALID;

		bool bEnablePerPolyCollision = false;

		/** Per LOD settings. Both are NumLODs entries long. */
		TArray<bool> bAllowCPUAccess;
		TArray<bool> bSupportUniformlyDistributedSampling;

		FName Name;
		uint8 NumLODs = 0;
		uint8 FirstLODAvailable = 0;
		uint8 FirstLODResident = 0;
		
		FPerPlatformInt MinLODs;
		FPerQualityLevelInt MinQualityLevelLODs;

		ASTOpSkeletalMeshObjectConvert();
		ASTOpSkeletalMeshObjectConvert(const ASTOpSkeletalMeshObjectConvert&) = delete;
		virtual ~ASTOpSkeletalMeshObjectConvert() override;

		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
	};
}

