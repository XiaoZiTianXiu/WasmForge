// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFInjectionSiteScopeAnimOps.h"

#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"

namespace UE::UAF
{
	FUAFPushInjectionSiteAnimOp::FUAFPushInjectionSiteAnimOp()
		: FUAFAnimOp(0, 0)
	{
		InitializeAs<FUAFPushInjectionSiteAnimOp>();
	}

	void FUAFPushInjectionSiteAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		EnclosingPushAnimOp = Evaluator.GetPushInjectionSiteAnimOp();
		Evaluator.SetPushInjectionSiteAnimOp(this);
	}

	FUAFPopInjectionSiteAnimOp::FUAFPopInjectionSiteAnimOp()
		: FUAFAnimOp(0, 0)
	{
		InitializeAs<FUAFPopInjectionSiteAnimOp>();
	}

	void FUAFPopInjectionSiteAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		// A copy of this op still points at the push of the original site, so it must not outlive that site.
		if (ensure(PushAnimOp != nullptr))
		{
			checkSlow(Evaluator.GetPushInjectionSiteAnimOp() == PushAnimOp);
			Evaluator.SetPushInjectionSiteAnimOp(PushAnimOp->GetEnclosingPushAnimOp());
		}
	}
}
