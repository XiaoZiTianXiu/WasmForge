// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFAppendNotifiesAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"

namespace UE::UAF
{
	FUAFAppendNotifiesAnimOp::FUAFAppendNotifiesAnimOp()
		: FUAFAnimOp(0, 0)
	{
		InitializeAs<FUAFAppendNotifiesAnimOp>();
	}

	void FUAFAppendNotifiesAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		TArray<FUAFNotifyDispatchEntry>& EvaluatorNotifies = Evaluator.GetNotifies();
		const int32 FirstAppendedIndex = EvaluatorNotifies.Num();
		EvaluatorNotifies.Append(Notifies);

		const void* InjectionSite = Evaluator.GetInjectionSite();
		for (int32 Index = FirstAppendedIndex; Index < EvaluatorNotifies.Num(); ++Index)
		{
			EvaluatorNotifies[Index].InjectionSite = InjectionSite;
		}
	}
}
