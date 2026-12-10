// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TraitCore/Trait.h"
#include "TraitInterfaces/IEvaluate.h"
#include "TraitInterfaces/IHierarchy.h"
#include "TraitInterfaces/IUpdate.h"
#include "Traits/MakeDynamicAdditiveTraitData.h"


namespace UE::UAF
{
	/**
	 * Make Dynamic Additive Trait
	 * 
	 * A trait that can generate an additive pose based on the input poses
	 * The Additive input is the pose to be turned additive 
	 * The Base input is the base to generate the additive against
	 */
	struct FMakeDynamicAdditiveTrait : FBaseTrait, IEvaluate, IHierarchy
	{
		DECLARE_ANIM_TRAIT(FMakeDynamicAdditiveTrait, FBaseTrait)
		
		using FSharedData = FMakeDynamicAdditiveTraitSharedData;

		struct FInstanceData : FTrait::FInstanceData
		{
			FTraitPtr Base;
			FTraitPtr Additive;
			
			void Construct(const FExecutionContext& Context, const FTraitBinding& Binding);
		};
		
		// IEvaluate impl
		virtual void PostEvaluate(FEvaluateTraversalContext& Context, const TTraitBinding<IEvaluate>& Binding) const override;
		
		// IHierarchy impl
		virtual uint32 GetNumChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding) const override;
		virtual void GetChildren(const FExecutionContext& Context, const TTraitBinding<IHierarchy>& Binding, FChildrenArray& Children) const override;
	};
}
