// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Extensions/IOutTimeExtension.h"
#include "Items/NavigationToolMarker.h"

#define UE_API SEQUENCENAVIGATOR_API

namespace UE::SequenceNavigator
{

/**
 * Navigation Tool Item representing a sequence marked frame range
 */
class FNavigationToolMarkRange
	: public FNavigationToolMarker
	, public IOutTimeExtension
{
public:
	UE_SEQUENCER_DECLARE_CASTABLE_API(UE_API, FNavigationToolMarkRange
		, FNavigationToolMarker
		, IOutTimeExtension)

	UE_API FNavigationToolMarkRange(INavigationTool& InTool
		, const FNavigationToolViewModelPtr& InParentItem
		, const TSharedPtr<FNavigationToolSequence>& InParentSequenceItem
		, const int32 InMarkedFrameIndex);

	//~ Begin INavigationToolItem
	UE_API virtual bool IsAllowedInTool() const override;
	UE_API virtual FText GetClassName() const override;
	//~ End INavigationToolItem

	//~ Begin IOutTimeExtension
	UE_API virtual FFrameNumber GetOutTime() const override;
	UE_API virtual void SetOutTime(const FFrameNumber& InTime) override;
	//~ End IOutTimeExtension

protected:
	//~ Begin FNavigationToolMarker
	UE_API virtual FString GetItemIdPrefix() const override;
	//~ End FNavigationToolMarker
};

} // namespace UE::SequenceNavigator

#undef UE_API
