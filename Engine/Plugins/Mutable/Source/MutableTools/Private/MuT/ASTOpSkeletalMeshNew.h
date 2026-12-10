// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/MutableMeshUVChannelInfo.h"
#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"


namespace UE::Mutable::Private
{
	struct FProgram;

	class ASTOpSkeletalMeshNew final : public ASTOp
	{
	public:
		/** Key is the Material Slot. */
		TArray<ASTChild> MaterialSlotMaterials;

		/** Key is the Material Slot. */
		TArray<FName> MaterialSlotNames;
		
		/** Key is the Material Slot. */
		TArray<uint32> MaterialSlotIds;

		/** Key is the Material Slot. */
		TArray<FMutableMeshUVChannelInfo> MaterialSlotUVChannelDensities;

		/** Key is the LOD Index. */
		TArray<ASTChild> LODs;
		
		/** Material to be used as overlay on top of the resulting skeletal mesh */
		ASTChild OverlayMaterial;
		
		/** Max distnace where the overlay material will stop being rendered.*/
		ASTChild OverlayMaterialMaxDrawDistance;
		
		/** Post Process Anim Blueprint of the resulting skeletal mesh. */
		ASTChild PostProcessAnimClass;

		ASTOpSkeletalMeshNew();
		ASTOpSkeletalMeshNew(const ASTOpSkeletalMeshNew&) = delete;
		virtual ~ASTOpSkeletalMeshNew() override;

		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp& OtherUntyped) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef MapChild) const override;
		virtual void Link(FProgram& Program, FLinkerOptions* Options) override;
	};
}

