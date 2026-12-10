// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassTranslator.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"

//----------------------------------------------------------------------//
//  UMassTranslator
//----------------------------------------------------------------------//

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassTranslator)
UMassTranslator::UMassTranslator()
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = (int32)EProcessorExecutionFlags::All;
}

void UMassTranslator::AddRequiredTagsToQuery(FMassEntityQuery& EntityQuery)
{
	EntityQuery.AddTagRequirements<EMassFragmentPresence::All>(RequiredTags);
}
