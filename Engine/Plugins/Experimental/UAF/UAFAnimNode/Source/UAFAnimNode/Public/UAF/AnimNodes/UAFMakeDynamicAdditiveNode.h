// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimOps/UAFMakeDynamicAdditiveAnimOp.h"

#include "UAFMakeDynamicAdditiveNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Node to generate an additive animation from Base and Source poses.
	// The output is an additive pose. Additive =  (Source - Base).
	// Generates an additive identity in case of a bad content setup.
	USTRUCT(DisplayName = "Make Dynamic Additive")
	struct FUAFMakeDynamicAdditiveNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// Node providing the base (reference) animation
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx BaseNode;

		// Node providing the Source animation to turn into an additive
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx SourceNode;

		// The space to compute the additive delta in.
		// Mesh and root space only affect rotations.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		EUAFAdditiveSpace AdditiveSpace = EUAFAdditiveSpace::Local;

#if WITH_EDITORONLY_DATA
		// Replaced by AdditiveSpace, Upgrade converts it.
		// Delete this and Upgrade together once every asset has been resaved.
		UPROPERTY()
		bool bMeshSpaceAdditive_DEPRECATED = false;
#endif

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		UE_API virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override;
#endif
	};

	class FUAFMakeDynamicAdditiveNode : public FUAFAnimNode
	{
	public:
		UE_API explicit FUAFMakeDynamicAdditiveNode(FUAFAnimGraphUpdateContext& Context, const FUAFMakeDynamicAdditiveNodeDesc& InData);

		// FUAFAnimNode impl
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		static constexpr int32 BaseChildIndex = 0;
		static constexpr int32 SourceChildIndex = 1;

		const FUAFMakeDynamicAdditiveNodeDesc& Data;
		FUAFMakeDynamicAdditiveAnimOp MakeDynamicAdditiveAnimOp;
	};
}

#undef UE_API
