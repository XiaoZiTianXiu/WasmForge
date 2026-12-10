// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/AST.h"

namespace UE::Mutable::Private
{
	/** Replace the overlay material of a material slot of a skeletal mesh, or the overlay material of the mesh. */
	class ASTOpSkeletalMeshOverlayMaterialModify final : public ASTOp
	{
	public:

		/** Material slot to modify by name. Used when MaterialSlotIndexToModify is INDEX_NONE. */
		FName MaterialSlotNameToModify;

		/** Material slot to modify by index. INDEX_NONE means target by MaterialSlotNameToModify. */
		int8 MaterialSlotIndexToModify = INDEX_NONE;

		/** True to replace the overlay material of the mesh. The slot fields are ignored. */
		bool bMeshOverlayMaterial = false;

		/** Skeletal mesh to modify. */
		ASTChild SkeletalMesh;

		/** New overlay material. Null leaves the target without one: a slot inherits the overlay material of the mesh, the mesh has none. */
		ASTChild NewMaterial;

	public:

		ASTOpSkeletalMeshOverlayMaterialModify();
		ASTOpSkeletalMeshOverlayMaterialModify(const ASTOpSkeletalMeshOverlayMaterialModify&) = delete;
		~ASTOpSkeletalMeshOverlayMaterialModify() override;

		// ASTOp interface.
		virtual EOpType GetOpType() const override;
		virtual uint32 Hash() const override;
		virtual void ForEachChild(const TFunctionRef<void(ASTChild&)>) override;
		virtual bool IsEqual(const ASTOp&) const override;
		virtual Ptr<ASTOp> Clone(MapChildFuncRef) const override;
		virtual void Link(FProgram&, FLinkerOptions*) override;
		virtual FSourceDataDescriptor GetSourceDataDescriptor(FGetSourceDataDescriptorContext*) const override;
	};
}
