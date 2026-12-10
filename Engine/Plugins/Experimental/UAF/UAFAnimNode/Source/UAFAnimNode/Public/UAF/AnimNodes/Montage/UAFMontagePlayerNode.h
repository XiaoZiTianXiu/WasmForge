// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFAnimNodeMontageTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFAppendNotifiesAnimOp.h"
#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"
#include "UObject/ObjectPtr.h"

class UAnimMontage;

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Anim Node to decompress and play the animation sequences within montages
	// Different from the regular SequencerPlayerNode since how much the animation advances each frame
	// is provided externally by the Montage Advance instead of handled internally to the anim node.
	class FUAFMontagePlayerNode : public FUAFAnimNode, public IUAFMontageDataNode
	{
	public:
		UE_API explicit FUAFMontagePlayerNode(FUAFAnimGraphUpdateContext& Context, const int32 InMontageInstanceID, const FName& InMontageName,
			const UAnimMontage* InMontage = nullptr);

		// Called by MakeAnimNode. Puts an implicit notify injection site around the node when its montage asks for one.
		UE_API static void PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);
		
		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
		// IUAFMontageDataNode impl
		virtual int32 GetMontageInstanceID() const override;
		
#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
	
	private:
		int32 MontageInstanceID = INDEX_NONE;
		FName MontageName = NAME_None;
		TObjectPtr<const UAnimMontage> Montage;
		FUAFDecompressAnimSequenceAnimOp DecompressAnimOp;

		// Emits the notifies of this montage instance, which the slot gathers.
		FUAFAppendNotifiesAnimOp AppendNotifiesAnimOp;

		// The decompress op followed by the notify op, used on the updates that have notifies.
		FUAFAnimOp* MontagePlayerOpsArray[2] = {};
		FUAFAnimOpArrayView MontagePlayerOps;
	};
}

#undef UE_API
