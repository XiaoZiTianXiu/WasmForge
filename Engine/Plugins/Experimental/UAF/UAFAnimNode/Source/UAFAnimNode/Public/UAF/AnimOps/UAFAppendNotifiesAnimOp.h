// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFAppendNotifiesAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFAppendNotifiesAnimOp
	 * Notify-only op that appends notifies collected via AddNotify to the evaluator during the notify pass.
	 */
	USTRUCT()
	struct FUAFAppendNotifiesAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFAppendNotifiesAnimOp)

		UE_API FUAFAppendNotifiesAnimOp();
		
		// Adds a notify entry for the given reference and returns it so the caller can populate the remaining fields.
		FUAFNotifyDispatchEntry& AddNotify(const FAnimNotifyEventReference& Ref);

		// Clears the cached notifies so nothing is dispatched this frame.
		void ClearNotifies();

		// Adds the given notify entries, which are moved from.
		void AppendNotifies(TArray<FUAFNotifyDispatchEntry>&& InNotifies);
		
		// FUAFAnimOp impl
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;

	private:
		// The notify dispatch entries to be added to the FUAFAnimOpNotifyEvaluator for this frame when EvaluateNotifies is called.
		UPROPERTY(VisibleAnywhere, Category=Properties)
		TArray<FUAFNotifyDispatchEntry> Notifies;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation
	
	inline FUAFNotifyDispatchEntry& FUAFAppendNotifiesAnimOp::AddNotify(const FAnimNotifyEventReference& Ref)
	{
		FUAFNotifyDispatchEntry& Entry = Notifies.AddDefaulted_GetRef();
		Entry.Ref = Ref;
		
		return Entry;
	}
	
	inline void FUAFAppendNotifiesAnimOp::AppendNotifies(TArray<FUAFNotifyDispatchEntry>&& InNotifies)
	{
		Notifies.Append(MoveTemp(InNotifies));
	}

	inline void FUAFAppendNotifiesAnimOp::ClearNotifies()
	{
		Notifies.Reset();
	}
}

#undef UE_API
