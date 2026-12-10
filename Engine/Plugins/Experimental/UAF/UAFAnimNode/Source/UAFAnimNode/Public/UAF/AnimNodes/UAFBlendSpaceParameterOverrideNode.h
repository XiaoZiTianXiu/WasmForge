// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "Math/Vector.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"

#include "UAFBlendSpaceParameterOverrideNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Blend Space Parameter Override pushes this so every blend space player beneath it samples at its position
	// instead of at the player's own inputs
	struct FUAFBlendSpaceParametersScope
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FUAFBlendSpaceParametersScope"));

		// The position to sample at (X and Y, Z is ignored)
		FVector BlendParameters = FVector::ZeroVector;
	};

	// Anim node shared data for overriding the position the blend spaces below it sample at. The players can sit
	// anywhere under the modifier, including ones made from code by a chooser or by motion matching.
	USTRUCT(DisplayName = "Blend Space Parameter Override")
	struct FUAFBlendSpaceParameterOverrideNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// The location on the x-axis to sample
		UPROPERTY(EditAnywhere, Category = Properties, DisplayName = "X", meta = (ShowOnNode))
		FBindableFloat XAxisSamplePoint = 0.0f;

		// The location on the y-axis to sample
		UPROPERTY(EditAnywhere, Category = Properties, DisplayName = "Y", meta = (ShowOnNode))
		FBindableFloat YAxisSamplePoint = 0.0f;

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Anim node instance for overriding the position the blend spaces below it sample at
	struct FUAFBlendSpaceParameterOverrideNode : public FUAFModifierAnimNode
	{
		UAF_DECLARE_ANIMNODE(FUAFBlendSpaceParameterOverrideNode)

		typedef FUAFBlendSpaceParameterOverrideNodeDesc DescType;

		explicit FUAFBlendSpaceParameterOverrideNode(EForceInit) : FUAFModifierAnimNode(ForceInit) {}
		UE_API FUAFBlendSpaceParameterOverrideNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendSpaceParameterOverrideNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// Required by TUAFAnimNodeDescContainer, which points a clone at the desc copy it read back
		void SetDesc(const FUAFBlendSpaceParameterOverrideNodeDesc& InDesc) { Data = &InDesc; }

	private:
		void ReadInputs(FUAFAnimGraphUpdateContext& Context);

		// A pointer rather than a reference so the EForceInit constructor can leave it uninitialized; a snapshot
		// restores it through the desc table (FUAFNetArchive::SerializeDescriptor)
		TNonNullPtr<const FUAFBlendSpaceParameterOverrideNodeDesc> Data { EDefaultConstructNonNullPtr::UnsafeDoNotUse };

		// In scope while the children are made and while they update, so a player made during either reads it
		FUAFBlendSpaceParametersScope Scope;
	};
}

#undef UE_API
