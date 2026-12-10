// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TraitCore/Trait.h"
#include "TraitInterfaces/IEvaluate.h"
#include "TraitInterfaces/IHierarchy.h"
#include "Traits/ApplyNamedSetTraitData.h"

namespace UE::UAF
{
	/**
	 * FApplyNamedSetTrait
	 *
	 * A trait that applies a new named set to evaluate with.
	 * Traits upstream will use the new named set to evaluate.
	 * The trait that consumes its output must handle mismatched named sets (e.g. layering).
	 */
	struct FApplyNamedSetTrait : FBaseTrait, IEvaluate, IHierarchy
	{
		DECLARE_ANIM_TRAIT(FApplyNamedSetTrait, FBaseTrait)

		using FSharedData = FApplyNamedSetSharedData;

		struct FInstanceData : FTrait::FInstanceData
		{
			FTraitPtr Input;

			void Construct(const FExecutionContext& Context, const FTraitBinding& Binding);
		};

		// IEvaluate impl
		virtual void PreEvaluate(FEvaluateTraversalContext& Context, const TTraitBinding<IEvaluate>& Binding) const override;
		virtual void PostEvaluate(FEvaluateTraversalContext& Context, const TTraitBinding<IEvaluate>& Binding) const override;

		// IHierarchy impl
		virtual uint32 GetNumChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding) const override;
		virtual void GetChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding, FChildrenArray& Children) const override;
	};
}
