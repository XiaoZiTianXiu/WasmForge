// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetFocusUtils.h"

#include "Algo/AnyOf.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/Events.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/SlateControlledConstruction.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/ISlateEditableTextWidget.h"
#include "Widgets/Text/SMultiLineEditableText.h"

namespace UE::SequencerWidgets::Private
{
	bool IsKeyConsumed(const ISlateEditableTextWidget& InEditableText, const FKeyEvent& InKeyEvent)
	{
		// Chords are commands rather than text, and a key producing no character (backspace, arrows, enter, ...) still belongs
		// to the field being edited even though it cannot be typed into it.
		if (InKeyEvent.IsControlDown() || InKeyEvent.IsAltDown())
		{
			return true;
		}

		const TCHAR Character = static_cast<TCHAR>(InKeyEvent.GetCharacter());
		return Character == 0 || InEditableText.CanTypeCharacter(Character);
	}

	template<typename WidgetType>
	FPendingWidgetFocus::FKeepFocusFilter MakeEditableTextFilter()
	{
		return [](const SWidget& InFocusedWidget, const FKeyEvent& InKeyEvent)
		{
			if (InFocusedWidget.GetWidgetClass().GetWidgetType() == WidgetType::StaticWidgetClass().GetWidgetType())
			{
				return IsKeyConsumed(static_cast<const WidgetType&>(InFocusedWidget), InKeyEvent);
			}
			return false;
		};
	}
}

FPendingWidgetFocus::FPendingWidgetFocus(TArray<FKeepFocusFilter> InFiltersKeepingFocus)
	: KeepingFocus(MoveTemp(InFiltersKeepingFocus))
{}

FPendingWidgetFocus FPendingWidgetFocus::MakeNoTextEdit()
{
	using namespace UE::SequencerWidgets::Private;

	TArray<FKeepFocusFilter> EditableTextFilters({
		MakeEditableTextFilter<SEditableText>(),
		MakeEditableTextFilter<SMultiLineEditableText>()
	});

	return FPendingWidgetFocus(MoveTemp(EditableTextFilters));
}

FPendingWidgetFocus::~FPendingWidgetFocus()
{
	PendingFocusFunction.Reset();

	if (FSlateApplication::IsInitialized())
	{	
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		if (PreInputKeyDownHandle.IsValid())
		{
			SlateApplication.OnApplicationPreInputKeyDownListener().Remove(PreInputKeyDownHandle);
		}
		if (PreInputButtonDownHandle.IsValid())
		{
			SlateApplication.OnApplicationMousePreInputButtonDownListener().Remove(PreInputButtonDownHandle);
		}
	}

	PreInputKeyDownHandle.Reset();
	PreInputButtonDownHandle.Reset();
}

void FPendingWidgetFocus::SetPendingFocusIfNeeded(const TWeakPtr<SWidget>& InWidget)
{
	PendingFocusWindow.Reset();

	if (!FSlateApplication::IsInitialized())
	{
		return;	
	}
	
	if (!IsEnabled())
	{
		return;
	}

	const TSharedPtr<SWidget> Widget = InWidget.Pin();
	if (!Widget)
	{
		PendingFocusFunction.Reset();
		return;
	}

	const TSharedPtr<SWindow> WidgetWindow = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
	if (!WidgetWindow)
	{
		PendingFocusFunction.Reset();
		return;
	}

	PendingFocusWindow = WidgetWindow;

	PendingFocusFunction = [WidgetFocus = InWidget]()
	{
		if (WidgetFocus.IsValid())
		{
			TSharedPtr<SWidget> Widget = WidgetFocus.Pin();
			FSlateApplication::Get().ForEachUser([&Widget](FSlateUser& User) 
			{
				User.SetFocus(Widget.ToSharedRef());
			});
		}
	};
}

void FPendingWidgetFocus::ResetPendingFocus()
{
	PendingFocusWindow.Reset();
	PendingFocusFunction.Reset();
}

void FPendingWidgetFocus::Enable(const bool InEnabled)
{
	PendingFocusWindow.Reset();

	if (!FSlateApplication::IsInitialized())
	{
		PendingFocusFunction.Reset();
		PreInputKeyDownHandle.Reset();
		PreInputButtonDownHandle.Reset();
		return;
	}
	
	FSlateApplication& SlateApplication = FSlateApplication::Get();
	if (PreInputKeyDownHandle.IsValid())
	{
		SlateApplication.OnApplicationPreInputKeyDownListener().Remove(PreInputKeyDownHandle);
		PreInputKeyDownHandle.Reset();
	}
	if (PreInputButtonDownHandle.IsValid())
	{
		SlateApplication.OnApplicationMousePreInputButtonDownListener().Remove(PreInputButtonDownHandle);
		PreInputButtonDownHandle.Reset();
	}

	PendingFocusFunction.Reset();

	if (InEnabled)
	{
		PreInputKeyDownHandle = SlateApplication.OnApplicationPreInputKeyDownListener().AddRaw(this, &FPendingWidgetFocus::OnPreInputKeyDown);
		PreInputButtonDownHandle = SlateApplication.OnApplicationMousePreInputButtonDownListener().AddRaw(this, &FPendingWidgetFocus::OnPreInputButtonDown);
	}
}

bool FPendingWidgetFocus::IsEnabled() const
{
	return PreInputKeyDownHandle.IsValid() && PreInputButtonDownHandle.IsValid();
}
	
void FPendingWidgetFocus::OnPreInputKeyDown(const FKeyEvent& InKeyEvent)
{
	if (PendingFocusFunction)
	{
		const TSharedPtr<SWindow> PinnedWindow = PendingFocusWindow.Pin();
		const bool bIsWindowReceivingKeys = PinnedWindow && (PinnedWindow->IsActive() || PinnedWindow->HasActiveChildren());
		if (bIsWindowReceivingKeys && CanFocusBeStolen(InKeyEvent))
		{
			PendingFocusFunction();
		}

		ResetPendingFocus();
	}
}

void FPendingWidgetFocus::OnPreInputButtonDown(const FPointerEvent&)
{
	// remove any pending focus as clicking a mouse button will set the focus
	// so this pending function should not interfere.
	ResetPendingFocus();
}

bool FPendingWidgetFocus::CanFocusBeStolen(const FKeyEvent& InKeyEvent) const
{
	if (KeepingFocus.IsEmpty() || !FSlateApplication::IsInitialized())
	{
		return true;
	}

	bool bShouldCurrentFocusBeKept = false;

	FSlateApplication::Get().ForEachUser([this, &InKeyEvent, &bShouldCurrentFocusBeKept](const FSlateUser& User)
	{
		if (const TSharedPtr<SWidget> FocusedWidget = User.GetFocusedWidget())
		{
			bShouldCurrentFocusBeKept |= Algo::AnyOf(KeepingFocus, [&FocusedWidget, &InKeyEvent](const FKeepFocusFilter& InFilter)
			{
				return InFilter(*FocusedWidget, InKeyEvent);
			});
		}
	});

	return !bShouldCurrentFocusBeKept;
}

