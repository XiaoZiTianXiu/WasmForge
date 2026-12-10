// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleView/SequencerSimpleViewExtender.h"

#include "Sequencer.h"
#include "SimpleView/SimpleViewTimeline.h"
#include "ToolableTimeline/ToolableTimeline.h"

namespace UE::Sequencer::SimpleView
{

TArray<ToolableTimeline::FRegisteredChannelFilter>& FSequencerSimpleViewExtender::GetRegisteredChannelFilters()
{
	static TArray<ToolableTimeline::FRegisteredChannelFilter> RegisteredFilters;
	return RegisteredFilters;
}

FSimpleMulticastDelegate& FSequencerSimpleViewExtender::OnChannelFiltersChanged()
{
	static FSimpleMulticastDelegate ChannelFiltersChangedDelegate;
	return ChannelFiltersChangedDelegate;
}

FSimpleMulticastDelegate& FSequencerSimpleViewExtender::OnAdditionalSelectedModelsChanged()
{
	static FSimpleMulticastDelegate AdditionalSelectedModelsChangedDelegate;
	return AdditionalSelectedModelsChangedDelegate;
}

FDelegateHandle FSequencerSimpleViewExtender::RegisterChannelFilter(ToolableTimeline::FChannelFilterFunction&& InFilter)
{
	ToolableTimeline::FRegisteredChannelFilter& Entry = GetRegisteredChannelFilters().AddDefaulted_GetRef();
	Entry.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	Entry.FilterFunction = MoveTemp(InFilter);

	OnChannelFiltersChanged().Broadcast();

	return Entry.Handle;
}

void FSequencerSimpleViewExtender::UnregisterChannelFilter(const FDelegateHandle& InDelegateHandle)
{
	GetRegisteredChannelFilters().RemoveAll([&InDelegateHandle]
		(const ToolableTimeline::FRegisteredChannelFilter& InFilter)
		{
			return InFilter.Handle == InDelegateHandle;
		});

	OnChannelFiltersChanged().Broadcast();
}

FDelegateHandle FSequencerSimpleViewExtender::RegisterAdditionalSelectedModels(FOnEnumerateAdditionalSimpleViewSelectedModels::FDelegate&& InDelegate)
{
	const FDelegateHandle DelegateHandle(FDelegateHandle::GenerateNewHandle);
	GetRegisteredAdditionalSelectedModels().Add(DelegateHandle, MoveTemp(InDelegate));

	OnAdditionalSelectedModelsChanged().Broadcast();

	return DelegateHandle;
}

void FSequencerSimpleViewExtender::UnregisterAdditionalSelectedModels(const FDelegateHandle& InDelegateHandle)
{
	GetRegisteredAdditionalSelectedModels().Remove(InDelegateHandle);

	OnAdditionalSelectedModelsChanged().Broadcast();
}

TMap<FDelegateHandle, FOnEnumerateAdditionalSimpleViewSelectedModels::FDelegate>& FSequencerSimpleViewExtender::GetRegisteredAdditionalSelectedModels()
{
	static TMap<FDelegateHandle, FOnEnumerateAdditionalSimpleViewSelectedModels::FDelegate> RegisteredAdditionalSelectedModels;
	return RegisteredAdditionalSelectedModels;
}

namespace Private
{
	static TArray<FOnCreateSimpleViewOverlayWidget>& GetRegisteredOverlayWidgetDelegates()
	{
		static TArray<FOnCreateSimpleViewOverlayWidget> RegisteredOverlayWidgets;
		return RegisteredOverlayWidgets;
	}
}

FDelegateHandle FSequencerSimpleViewExtender::RegisterOverlayWidget(FOnCreateSimpleViewOverlayWidget InDelegate)
{
	TArray<FOnCreateSimpleViewOverlayWidget>& Registered = Private::GetRegisteredOverlayWidgetDelegates();
	Registered.Add(MoveTemp(InDelegate));
	return Registered.Last().GetHandle();
}

void FSequencerSimpleViewExtender::UnregisterOverlayWidget(const FDelegateHandle& InDelegateHandle)
{
	Private::GetRegisteredOverlayWidgetDelegates().RemoveAll(
		[&InDelegateHandle](const FOnCreateSimpleViewOverlayWidget& InDelegate)
		{
			return InDelegate.GetHandle() == InDelegateHandle;
		});
}

TArrayView<const FOnCreateSimpleViewOverlayWidget> FSequencerSimpleViewExtender::GetRegisteredOverlayWidgets()
{
	return Private::GetRegisteredOverlayWidgetDelegates();
}

void FSequencerSimpleViewExtender::RequestRevalidateSimpleViewChannelFilters(const ISequencer& InSequencer)
{
	// FSequencer is the only ISequencer implementation
	const FSequencer& Sequencer = static_cast<const FSequencer&>(InSequencer);

	const TSharedPtr<FSimpleViewTimeline> Timeline = Sequencer.GetSimpleViewTimeline();
	if (!Timeline.IsValid())
	{
		return;
	}

	Timeline->RequestRevalidateChannelFilters();
}

const TSet<TWeakViewModelPtr<FChannelModel>>& FSequencerSimpleViewExtender::GetSimpleViewPreFilterChannelModels(const ISequencer& InSequencer)
{
	static const TSet<TWeakViewModelPtr<FChannelModel>> EmptyChannelModels;

	// FSequencer is the only ISequencer implementation
	const FSequencer& Sequencer = static_cast<const FSequencer&>(InSequencer);

	const TSharedPtr<FSimpleViewTimeline> Timeline = Sequencer.GetSimpleViewTimeline();
	if (!Timeline.IsValid())
	{
		return EmptyChannelModels;
	}

	return Timeline->GetPreFilterChannelModels();
}

uint32 FSequencerSimpleViewExtender::GetSimpleViewChannelModelsSerialNumber(const ISequencer& InSequencer)
{
	// FSequencer is the only ISequencer implementation
	const FSequencer& Sequencer = static_cast<const FSequencer&>(InSequencer);

	const TSharedPtr<FSimpleViewTimeline> Timeline = Sequencer.GetSimpleViewTimeline();
	if (!Timeline.IsValid())
	{
		return 0;
	}

	return Timeline->GetChannelModelsSerialNumber();
}

} // UE::Sequencer::SimpleView
