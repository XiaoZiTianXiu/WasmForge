// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"

class UAnimSequence;

namespace UE::Anim
{
	class IAnimSequenceCompilingManager
	{
	public:
		/** Ensures that, in case of any, compilation tasks for the provided Animation Sequences has been completed */
		ENGINE_API static void FinishCompilation(TArrayView<UAnimSequence* const> InAnimSequences);
	};
}

#endif // WITH_EDITOR