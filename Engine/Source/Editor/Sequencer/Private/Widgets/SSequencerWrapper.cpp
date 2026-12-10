// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSequencerWrapper.h"

#include "SSequencer.h"
#include "Widgets/SNullWidget.h"

namespace UE::Sequencer
{
void SSequencerWrapperWidget::Construct(const FArguments& InArgs, const TSharedRef<SSequencer>& InSequencerWidget)
{
	SequencerWidget = InSequencerWidget;
	ChildSlot
	[
		SequencerWidget.ToSharedRef()
	];
}

void SSequencerWrapperWidget::DestroySequencerWidget()
{
	ChildSlot
	[
		SNullWidget::NullWidget
	];
	SequencerWidget.Reset();
}

void SSequencerWrapperWidget::EnablePendingFocusOnHovering(const bool InEnabled)
{
	if (SequencerWidget)
	{
		SequencerWidget->EnablePendingFocusOnHovering(InEnabled);
	}
}
}
