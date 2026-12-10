// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TraitCore/Trait.h"
#include "TraitInterfaces/ITimelinePlayer.h"
#include "TraitInterfaces/IUpdate.h"
#include "Traits/NotifyDispatcherTraitData.h"

namespace UE::UAF
{
	/**
	 * FNotifyDispatcherTrait
	 * 
	 * A trait that dispatches notifies according to a timeline advancing
	 */
	struct FNotifyDispatcherTrait : FAdditiveTrait, ITimelinePlayer
	{
		DECLARE_ANIM_TRAIT(FNotifyDispatcherTrait, FAdditiveTrait)

		using FSharedData = FAnimNextNotifyDispatcherTraitSharedData;

		struct FInstanceData : FTrait::FInstanceData
		{
		};

		// ITimelinePlayer impl
		virtual void AdvanceBy(FExecutionContext& Context, const TTraitBinding<ITimelinePlayer>& Binding, float DeltaTime, bool bDispatchEvents) const override;
	};
}
