// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/UndoCaptureParticipant.h"

#include "Containers/Array.h"
#include "Features/IModularFeatures.h"

namespace UE::ToolsetRegistry
{
	const FName IUndoCaptureParticipant::ModularFeatureName(
		TEXT("ToolsetRegistryUndoCaptureParticipant"));

	bool IsDerivedEditorState(const UObject& Object)
	{
		IModularFeatures::FScopedLockModularFeatureList ScopedLock;
		const TArray<IUndoCaptureParticipant*> Participants =
			IModularFeatures::Get().GetModularFeatureImplementations<IUndoCaptureParticipant>(
				IUndoCaptureParticipant::ModularFeatureName);
		for (const IUndoCaptureParticipant* Participant : Participants)
		{
			if (Participant->IsDerivedEditorState(Object))
			{
				return true;
			}
		}
		return false;
	}

	void NotifyUndoCaptureRolledBack(TConstArrayView<UObject*> RestoredAssets)
	{
		if (RestoredAssets.IsEmpty())
		{
			return;
		}
		// Copied out of the lock, which a participant's rebuild must not run under: it runs
		// arbitrary editor code, and anything there that registers a feature needs the lock.
		TArray<IUndoCaptureParticipant*> Participants;
		{
			IModularFeatures::FScopedLockModularFeatureList ScopedLock;
			Participants =
				IModularFeatures::Get().GetModularFeatureImplementations<IUndoCaptureParticipant>(
					IUndoCaptureParticipant::ModularFeatureName);
		}
		for (IUndoCaptureParticipant* Participant : Participants)
		{
			Participant->PostRollback(RestoredAssets);
		}
	}
}
