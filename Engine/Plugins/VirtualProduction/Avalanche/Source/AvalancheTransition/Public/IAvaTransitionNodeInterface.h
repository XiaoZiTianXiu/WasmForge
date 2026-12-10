// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAvaTransitionNodeInterface.generated.h"

struct FAvaTransitionBehaviorInstanceCache;

/** Interface that enable nodes that store a Behavior Instance Cache to expose this execution cache for others like function libraries to retrieve it */
UINTERFACE(MinimalAPI, meta=(DisplayName="Motion Design Transition Node Interface", CannotImplementInterfaceInBlueprint))
class UAvaTransitionNodeInterface : public UInterface
{
	GENERATED_BODY()
};

class IAvaTransitionNodeInterface
{
	GENERATED_BODY()

public:
	virtual const FAvaTransitionBehaviorInstanceCache& GetBehaviorInstanceCache() const = 0;
};
