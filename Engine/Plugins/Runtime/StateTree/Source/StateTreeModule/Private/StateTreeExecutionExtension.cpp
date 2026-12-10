// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeExecutionExtension.h"
#include "StateTreeExecutionTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeExecutionExtension)


FStateTreeExecutionExtension::FNextTickArguments::FNextTickArguments()
	: Reason(UE::StateTree::ETickReason::None)
{
}

FStateTreeExecutionExtension::FNextTickArguments::FNextTickArguments(UE::StateTree::ETickReason InReason)
	: Reason(InReason)
{ }

