// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"

class FUICommandList;
class ITimeSliderController;
class FCurveEditor;
class FSequencer;

namespace UE::Sequencer
{
class FCurveModelSyncer;
class FLinkedFilterViewModel;

/** Init args for FCurveEditorWidgetOwner */
struct FCurveEditorWidgetOwnerArgs
{
	TSharedRef<FSequencer> Sequencer; 
	
	TSharedRef<FCurveEditor> CurveEditor;
	TSharedRef<ITimeSliderController> TimeSliderController;
	
	TSharedRef<FLinkedFilterViewModel> FilteringViewModel;
	TSharedRef<FUICommandList> CommandList;
	
	FCurveModelSyncer& CurveModelSyncer;

	FCurveEditorWidgetOwnerArgs(
		const TSharedRef<FSequencer>& Sequencer, 
		const TSharedRef<FCurveEditor>& CurveEditor, const TSharedRef<ITimeSliderController>& TimeSliderController, 
		const TSharedRef<FLinkedFilterViewModel>& FilteringViewModel, const TSharedRef<FUICommandList>& CommandList,
		FCurveModelSyncer& CurveModelSyncer UE_LIFETIMEBOUND
		)
		: Sequencer(Sequencer)
		, CurveEditor(CurveEditor)
		, TimeSliderController(TimeSliderController)
		, FilteringViewModel(FilteringViewModel)
		, CommandList(CommandList)
		, CurveModelSyncer(CurveModelSyncer)
	{}
};
} // namespace UE::Sequencer
