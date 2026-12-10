// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "ObjectTrace.h"

namespace UE::UAF
{
	namespace Private
	{
		// Whether an AnimOp type can only be part of a top-level list, such as FUAFSkipAnimOp
		template<typename AnimOpType>
		inline constexpr bool TIsTopLevelOnlyAnimOp = requires { AnimOpType::bIsTopLevelOnlyAnimOp; };
	}

	/**
	 * TUAFAnimOpTuple
	 *
	 * A tuple of AnimOps.
	 * AnimOps are evaluated in the order specified: left to right.
	 */
	template<typename... AnimOpTypes>
	struct TUAFAnimOpTuple : public FUAFAnimOpListBase
	{
		// A skip counts top-level entries, which a tuple does not have
		static_assert((!Private::TIsTopLevelOnlyAnimOp<AnimOpTypes> && ...), "A skip AnimOp cannot be part of a tuple, it must be a top-level AnimOp.");

		TUAFAnimOpTuple();

		// Returns the AnimOp with the specified index from the specified order
		template<uint32 Index> UE_REWRITE decltype(auto) Get();
		template<uint32 Index> UE_REWRITE decltype(auto) Get() const;

		// FUAFAnimOp impl
		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;
		virtual void EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Evaluator) override;

	protected:
		// FUAFAnimOpListBase impl
		virtual void GetAnimOps(TAdderRef<const FUAFAnimOp*> OutAnimOps) const override;

		// A list of AnimOps, evaluated left to right
		TTuple<AnimOpTypes...> AnimOps;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template<typename... AnimOpTypes>
	inline TUAFAnimOpTuple<AnimOpTypes...>::TUAFAnimOpTuple()
		: FUAFAnimOpListBase()
	{
		InitializeAs<TUAFAnimOpTuple<AnimOpTypes...>>();
	}

	template<typename... AnimOpTypes>
	template<uint32 Index>
	inline decltype(auto) TUAFAnimOpTuple<AnimOpTypes...>::Get()
	{
		return AnimOps.template Get<Index>();
	}

	template<typename... AnimOpTypes>
	template<uint32 Index>
	inline decltype(auto) TUAFAnimOpTuple<AnimOpTypes...>::Get() const
	{
		return AnimOps.template Get<Index>();
	}

	template<typename... AnimOpTypes>
	inline void TUAFAnimOpTuple<AnimOpTypes...>::GetAnimOps(TAdderRef<const FUAFAnimOp*> OutAnimOps) const
	{
		VisitTupleElements([&OutAnimOps](auto& AnimOp) { OutAnimOps.Add(&AnimOp); }, AnimOps);
	}

	template<typename... AnimOpTypes>
	inline void TUAFAnimOpTuple<AnimOpTypes...>::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		TUAFStack<FPoseValueBundleCoWRef>& EvaluationStack = Evaluator.GetEvaluationStack();

		VisitTupleElements(
			[&Evaluator, &EvaluationStack](auto& AnimOp)
			{
				if (EvaluationStack.Num() < AnimOp.GetNumInputs()) [[unlikely]]
				{
					UE_LOGF(LogAnimation, Warning, "Too few inputs provided, AnimOp will be skipped.");
					return;
				}

				AnimOp.EvaluateValues(Evaluator);

#if UE_UAF_VALIDATE_MAPPED_VALUES
				Evaluator.ValidateAnimOpOutput(AnimOp);
#endif
			}, AnimOps);
		
#if UAF_TRACE_ENABLED
		// trace child op references
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			int Index = 0;
			VisitTupleElements(
				[&Evaluator, &Index, this](auto& AnimOp)
				{
					UScriptStruct* Struct = const_cast<UScriptStruct*>(AnimOp.GetStruct());
					TRACE_INSTANCE(Evaluator.GetHostObject(), AnimOp.GetDebugInstanceId(), Evaluator.DebugContext.OuterGraphId, Struct, Struct->GetName());
						
					FUAFAnimStructDebugProperties OpRef;
					OpRef.Id = AnimOp.GetDebugInstanceId();
					OpRef.GraphInstanceId = Evaluator.DebugContext.OuterGraphId;
					UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), FName("Op",Index), FStructView::Make(OpRef));
					Index++;
				} , AnimOps);
		}
#endif
	}

	template<typename... AnimOpTypes>
	inline void TUAFAnimOpTuple<AnimOpTypes...>::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		VisitTupleElements(
			[&Evaluator](auto& AnimOp)
			{
				if (!AnimOp.HasEvaluateNotifies()) [[likely]]
				{
					// We skip AnimOps that don't implement EvaluateNotifies since most of them don't
					return;
				}

				AnimOp.EvaluateNotifies(Evaluator);
			}, AnimOps);
	}

	template<typename... AnimOpTypes>
	inline void TUAFAnimOpTuple<AnimOpTypes...>::EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Evaluator)
	{
		VisitTupleElements(
			[&Evaluator](auto& AnimOp)
			{
				AnimOp.EvaluateSynchronization(Evaluator);
			}, AnimOps);
	}
}
