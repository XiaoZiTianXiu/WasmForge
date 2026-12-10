// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNodeMessages.h"

namespace UE { namespace Anim {

// Scoped graph message used to synchronize tick records using inertialization 
class FAnimInertializationSyncScope : public IGraphMessage
{
	DECLARE_ANIMGRAPH_MESSAGE_API(FAnimInertializationSyncScope, ENGINE_API)
};

}} // namespace UE::Anim
