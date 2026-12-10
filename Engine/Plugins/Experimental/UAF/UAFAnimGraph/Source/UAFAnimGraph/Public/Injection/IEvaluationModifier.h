// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::UAF
{
	struct FEvaluateTraversalContext;
};

namespace UE::UAF
{
	// Override point allowing injection sites to take over evaluation and inject their own tasks
	struct IEvaluationModifier
	{
		virtual ~IEvaluationModifier() = default;

		// Called before an injection site trait's children are evaluated
		virtual void PreEvaluate(FEvaluateTraversalContext& Context) const = 0;

		// Called after an injection site trait's children are evaluated
		virtual void PostEvaluate(FEvaluateTraversalContext& Context) const = 0;
	};
}
