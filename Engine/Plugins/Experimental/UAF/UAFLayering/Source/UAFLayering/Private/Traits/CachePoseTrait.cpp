// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "CachePoseTrait.h"
#include "Tasks/UAFCachePoseTask.h"

namespace UE::UAF
{
AUTO_REGISTER_ANIM_TRAIT(FCachePoseTrait)

// Trait implementation boilerplate
#define TRAIT_INTERFACE_ENUMERATOR(GeneratorMacro) \
GeneratorMacro(IEvaluate) \

GENERATE_ANIM_TRAIT_IMPLEMENTATION(FCachePoseTrait, TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_EVENT_ENUMERATOR)
#undef TRAIT_INTERFACE_ENUMERATOR

	
void FCachePoseTrait::PostEvaluate(FEvaluateTraversalContext& Context, const TTraitBinding<IEvaluate>& Binding) const
{	
	Context.AppendTask(FUAFCachePoseTask::Make());
	
	IEvaluate::PostEvaluate(Context, Binding);
}
}
