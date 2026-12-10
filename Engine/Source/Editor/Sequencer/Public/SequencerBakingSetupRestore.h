// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Misc/Optional.h"

#define UE_API SEQUENCER_API

class ISequencer;

namespace UE::Sequencer
{

	class FSequencerBakingSetupRestore 
	{
	public:
		FSequencerBakingSetupRestore() = delete;
		UE_API FSequencerBakingSetupRestore(TSharedPtr<ISequencer>& SequencerPtr);
		UE_API ~FSequencerBakingSetupRestore();
		
	private:
		TWeakPtr<ISequencer> WeakSequencer;
		TOptional<bool> bRestoreShouldEvaluateSubSequencesInIsolation;
		
	};

} // namespace UE::Sequencer

#undef UE_API
