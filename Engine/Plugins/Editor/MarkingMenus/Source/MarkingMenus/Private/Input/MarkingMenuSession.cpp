// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/MarkingMenuSession.h"

#include "Containers/ArrayView.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/MarkingMenuGeometry.h"
#include "Logging/LogMacros.h"
#include "MarkingMenusLog.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Rendering/SlateRenderer.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolMenus.h"
#include "Widgets/MarkingMenuItemBox.h"

namespace UE::MarkingMenus::Private::Session
{
	static FMarkingMenuViewItem MakeSessionViewItem(const FMarkingMenuItem& InItem)
	{
		FMarkingMenuViewItem ViewItem;
		ViewItem.Label = InItem.Label;
		ViewItem.Icon = InItem.Icon;
		ViewItem.bEnabled = InItem.IsEnabled();
		ViewItem.bChecked = InItem.IsChecked();
		ViewItem.bIsSubMenu = InItem.bIsSubMenu;
		return ViewItem;
	}
}

FMarkingMenuSession::FMarkingMenuSession(const FMarkingMenuInvocation& InInvocation, UToolMenu* InGeneratedMenu, FMarkingMenuLayout InLayout, const FMarkingMenuInputSettings& InSettings, double InStartTime, bool bInStartVisual, TFunction<FMarkingMenuLayout(const UToolMenu&)> InLayoutResolver)
	: Invocation(InInvocation)
	, GeneratedMenu(InGeneratedMenu)
	, Layout(MoveTemp(InLayout))
	, ViewState(MakeShared<FMarkingMenuViewState>())
	, CursorScreen(InInvocation.ScreenPosition)
	, DPIScale(InInvocation.DPIScale > 0.0f ? InInvocation.DPIScale : 1.0f)
	, LayoutResolver(MoveTemp(InLayoutResolver))
{
	GestureSettings.PopupDelaySeconds = InSettings.HoldDelaySeconds;
	GestureSettings.DeadZone = InSettings.DeadZone;
	GestureSettings.SelectionRadius = InSettings.SelectionRadius;
	Recognizer.Begin(Invocation.ScreenPosition / DPIScale, InStartTime, GestureSettings, bInStartVisual);

	ViewState->OriginScreen = Invocation.ScreenPosition;
	ViewState->SelectionRadius = InSettings.SelectionRadius;
	RefreshViewState();
}

void FMarkingMenuSession::UpdateCursor(const FVector2f& InScreenPosition, double InTime)
{
	CursorScreen = InScreenPosition;
	Recognizer.Update(InScreenPosition / DPIScale, InTime);
	TryOpenSubMenu(InTime);
	RefreshViewState();
}

void FMarkingMenuSession::Tick(double InTime)
{
	Recognizer.Tick(InTime);

	// A cursor resting on a submenu box gets no move to open it, and a stroke shows the menu by pausing, so that case is
	// one such rest. Each pause is tried once, identified by its start, so a submenu that can't open isn't retried every tick.
	const double PauseStartTime = Recognizer.GetPauseStartTime();
	if (IsMenuVisible()
		&& InTime - PauseStartTime >= GestureSettings.PopupDelaySeconds
		&& (!TriedPauseStartTime.IsSet() || TriedPauseStartTime.GetValue() != PauseStartTime))
	{
		TriedPauseStartTime = PauseStartTime;
		TryOpenSubMenu(InTime);
	}
	RefreshViewState();
}

bool FMarkingMenuSession::HasLeftDeadZone() const
{
	return bHasOpenedSubMenu || Recognizer.HasLeftDeadZone();
}

bool FMarkingMenuSession::IsMenuVisible() const
{
	return Recognizer.GetMode() == EMarkingMenuGestureMode::Visual;
}

const FMarkingMenuItem* FMarkingMenuSession::GetSelectableItem() const
{
	return FindSelection().Item;
}

const FMarkingMenuInvocation& FMarkingMenuSession::GetInvocation() const
{
	return Invocation;
}

UToolMenu* FMarkingMenuSession::GetGeneratedMenu() const
{
	return GeneratedMenu.Get();
}

TSharedRef<const FMarkingMenuViewState> FMarkingMenuSession::GetViewState() const
{
	return ViewState;
}

TOptional<int32> FMarkingMenuSession::GetOverflowRowUnderCursor() const
{
	// Rows are only drawn in visual mode, so a flick through their area must not reach one.
	return IsMenuVisible() ? UE::MarkingMenus::GetOverflowRowForOffset(Recognizer.GetOffset(), Layout.Overflow.Num()) : TOptional<int32>();
}

TOptional<EMarkingMenuSlot> FMarkingMenuSession::GetSlotBoxUnderCursor() const
{
	const FVector2f Offset = Recognizer.GetOffset();
	if (!IsMenuVisible() || Offset.Size() < GestureSettings.SelectionRadius)
	{
		return TOptional<EMarkingMenuSlot>();
	}
	return UE::MarkingMenus::GetSlotBoxForOffset(Offset, TConstArrayView<FVector2f>(ViewState->SlotBoxSizes.GetData(), MarkingMenuRadialSlotCount));
}

FMarkingMenuSession::FSelection FMarkingMenuSession::FindSelection() const
{
	FSelection Selection;
	const FMarkingMenuItem* Item = nullptr;

	const TOptional<int32> OverflowRow = GetOverflowRowUnderCursor();
	if (OverflowRow.IsSet())
	{
		Item = &Layout.Overflow[OverflowRow.GetValue()];
		Selection.OverflowRow = OverflowRow;
	}
	else
	{
		// A hovered box wins over the direction, so a disabled box under the cursor selects nothing.
		TOptional<EMarkingMenuSlot> Slot = GetSlotBoxUnderCursor();
		if (!Slot.IsSet())
		{
			Slot = Recognizer.GetHighlightedSlot();
		}
		if (Slot.IsSet())
		{
			Item = Layout.GetSlotItem(Slot.GetValue());
			Selection.Slot = Slot;
		}
	}

	if (Item != nullptr && !Item->bIsSubMenu && Item->IsEnabled())
	{
		Selection.Item = Item;
	}
	else
	{
		Selection = FSelection();
	}
	return Selection;
}

void FMarkingMenuSession::TryOpenSubMenu(double InTime)
{
	// The Overflow rows lie past the submenu radius in S, SE and SW, and a row under the cursor wins over the slot
	// behind it, as in FindSelection.
	if (GetOverflowRowUnderCursor().IsSet())
	{
		return;
	}

	// A hovered box opens its submenu without reaching the radius; otherwise the direction slot needs the radius.
	TOptional<EMarkingMenuSlot> Slot = GetSlotBoxUnderCursor();
	if (!Slot.IsSet())
	{
		Slot = Recognizer.GetHighlightedSlot();
		if (!Slot.IsSet() || Recognizer.GetOffset().Size() < UE::MarkingMenus::MarkingMenuSubmenuRadius)
		{
			return;
		}
	}

	const FMarkingMenuItem* Item = Layout.GetSlotItem(Slot.GetValue());
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (Item == nullptr || !Item->bIsSubMenu || ToolMenus == nullptr)
	{
		return;
	}

	// A Marking Menu entry without a target is disabled, and must never open.
	if (!Item->IsEnabled())
	{
		return;
	}

	// The Overflow rows lie past S, so a drag toward them must cross S without opening it; only a rest opens it.
	if (IsMenuVisible()
		&& Slot.GetValue() == EMarkingMenuSlot::S
		&& !Layout.Overflow.IsEmpty()
		&& InTime - Recognizer.GetPauseStartTime() < GestureSettings.PopupDelaySeconds)
	{
		return;
	}

	// The cursor stays past the radius until it moves, so a submenu that cannot open is retried on every move.
	UToolMenu* SubMenu = nullptr;
	if (!Item->SubMenuName.IsNone())
	{
		const UToolMenu* CurrentMenu = GeneratedMenu.Get();
		if (CurrentMenu != nullptr)
		{
			SubMenu = ToolMenus->GenerateMenu(Item->SubMenuName, CurrentMenu->Context);
		}
	}
	else
	{
		SubMenu = ToolMenus->GenerateSubMenu(GeneratedMenu.Get(), Item->EntryName);
	}

	FMarkingMenuLayout SubMenuLayout;
	if (SubMenu != nullptr)
	{
		SubMenuLayout = LayoutResolver ? LayoutResolver(*SubMenu) : UE::MarkingMenus::ResolveLayout(*SubMenu);
	}
	if (SubMenu == nullptr || SubMenuLayout.IsEmpty())
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Submenu '%ls' has no usable entries; keeping the current menu.", *Item->EntryName.ToString());
		return;
	}

	const bool bWasVisual = IsMenuVisible();
	GeneratedMenu.Reset(SubMenu);
	Layout = MoveTemp(SubMenuLayout);
	Recognizer.Begin(CursorScreen / DPIScale, InTime, GestureSettings, bWasVisual);
	ViewState->OriginScreen = CursorScreen;
	bHasOpenedSubMenu = true;
}

void FMarkingMenuSession::RefreshViewState()
{
	ViewState->CursorScreen = CursorScreen;
	ViewState->bMenuVisible = IsMenuVisible();

	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		const TOptional<FMarkingMenuItem>& LayoutItem = Layout.Slots[SlotIndex];
		if (LayoutItem.IsSet())
		{
			ViewState->Slots[SlotIndex] = UE::MarkingMenus::Private::Session::MakeSessionViewItem(LayoutItem.GetValue());
		}
		else
		{
			ViewState->Slots[SlotIndex].Reset();
		}
	}

	ViewState->Overflow.Reset();
	for (const FMarkingMenuItem& OverflowItem : Layout.Overflow)
	{
		ViewState->Overflow.Add(UE::MarkingMenus::Private::Session::MakeSessionViewItem(OverflowItem));
	}

	// Without a renderer nothing can be measured, so every box stays empty and selection is direction-only.
	TSharedPtr<FSlateFontMeasure> FontMeasure;
	if (FSlateApplication::IsInitialized())
	{
		const FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
		if (Renderer != nullptr)
		{
			FontMeasure = Renderer->GetFontMeasureService();
		}
	}
	const FSlateFontInfo Font = UE::MarkingMenus::Private::GetMarkingMenuItemFont();
	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		FVector2f BoxSize = FVector2f::ZeroVector;
		if (FontMeasure.IsValid() && ViewState->Slots[SlotIndex].IsSet())
		{
			BoxSize = UE::MarkingMenus::Private::MeasureMarkingMenuItemBox(ViewState->Slots[SlotIndex].GetValue(), *FontMeasure, Font);
			BoxSize.X = FMath::Max(BoxSize.X, UE::MarkingMenus::MarkingMenuSlotMinWidth);
		}
		ViewState->SlotBoxSizes[SlotIndex] = BoxSize;
	}

	const FSelection Selection = FindSelection();
	ViewState->HighlightedSlot = Selection.Slot;
	ViewState->HighlightedOverflowRow = Selection.OverflowRow;
}
