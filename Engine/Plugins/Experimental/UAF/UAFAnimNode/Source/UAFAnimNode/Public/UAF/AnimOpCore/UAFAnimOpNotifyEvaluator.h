// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "UAF/AnimOpCore/UAFAnimOpEvaluator.h"
#include "UAF/AnimOps/UAFInjectionSiteScopeAnimOps.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FUAFNotifyInjectionSiteAnimNode;

	/** Output of AnimOp notify evaluation. Stored as payload struct so we can avoid frequent method signature changes. */
	struct FUAFNotifyEvaluationResult
	{
		// Notifies sampled over the current frame's advanced interval.
		TArray<FUAFNotifyDispatchEntry> Notifies;

		// Speculative one-frame-ahead notifies (same delta / phase velocity) for prediction-enabled consumers.
		TArray<FUAFNotifyDispatchEntry> PredictedNotifies;
	};

	/**
	 * FUAFAnimOpNotifyEvaluator
	 *
	 * The AnimOp notify evaluator provides the necessary machinery for notify evaluation.
	 */
	class FUAFAnimOpNotifyEvaluator : public FUAFAnimOpEvaluator
	{
	public:
		UE_API FUAFAnimOpNotifyEvaluator(UObject* HostObject, FUAFNotifyEvaluationResult& InResult);
		UE_API ~FUAFAnimOpNotifyEvaluator();

		// Returns the list of notifies currently being evaluated
		[[nodiscard]] TArray<FUAFNotifyDispatchEntry>& GetNotifies();
		[[nodiscard]] const TArray<FUAFNotifyDispatchEntry>& GetNotifies() const;

		// Returns the speculative one-frame-ahead notifies (same delta / phase velocity) for prediction.
		[[nodiscard]] TArray<FUAFNotifyDispatchEntry>& GetPredictedNotifies();
		[[nodiscard]] const TArray<FUAFNotifyDispatchEntry>& GetPredictedNotifies() const;

		// Returns the nearest injection site above the AnimOp being evaluated, or nullptr.
		// Producers copy it into the notifies they add.
		[[nodiscard]] const FUAFNotifyInjectionSiteAnimNode* GetInjectionSite() const;

	private:
		// Returns the push of the innermost open injection site, or nullptr.
		[[nodiscard]] const FUAFPushInjectionSiteAnimOp* GetPushInjectionSiteAnimOp() const;

		// Sets the push of the innermost open injection site, see FUAFPushInjectionSiteAnimOp.
		void SetPushInjectionSiteAnimOp(const FUAFPushInjectionSiteAnimOp* InPushAnimOp);

		// Destination for produced notifies, owned by the caller of EvaluateNotifies.
		FUAFNotifyEvaluationResult& Result;

		// The push of the innermost injection site whose AnimOps are being evaluated. Not owned.
		const FUAFPushInjectionSiteAnimOp* PushInjectionSiteAnimOp = nullptr;

		friend FUAFPushInjectionSiteAnimOp;
		friend FUAFPopInjectionSiteAnimOp;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline TArray<FUAFNotifyDispatchEntry>& FUAFAnimOpNotifyEvaluator::GetNotifies()
	{
		return Result.Notifies;
	}

	inline const TArray<FUAFNotifyDispatchEntry>& FUAFAnimOpNotifyEvaluator::GetNotifies() const
	{
		return Result.Notifies;
	}

	inline TArray<FUAFNotifyDispatchEntry>& FUAFAnimOpNotifyEvaluator::GetPredictedNotifies()
	{
		return Result.PredictedNotifies;
	}

	inline const TArray<FUAFNotifyDispatchEntry>& FUAFAnimOpNotifyEvaluator::GetPredictedNotifies() const
	{
		return Result.PredictedNotifies;
	}

	inline const FUAFNotifyInjectionSiteAnimNode* FUAFAnimOpNotifyEvaluator::GetInjectionSite() const
	{
		return PushInjectionSiteAnimOp != nullptr ? PushInjectionSiteAnimOp->GetInjectionSite() : nullptr;
	}

	inline const FUAFPushInjectionSiteAnimOp* FUAFAnimOpNotifyEvaluator::GetPushInjectionSiteAnimOp() const
	{
		return PushInjectionSiteAnimOp;
	}

	inline void FUAFAnimOpNotifyEvaluator::SetPushInjectionSiteAnimOp(const FUAFPushInjectionSiteAnimOp* InPushAnimOp)
	{
		PushInjectionSiteAnimOp = InPushAnimOp;
	}
}

#undef UE_API
