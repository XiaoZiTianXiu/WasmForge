// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Misc/EnumClassFlags.h"
#include "Widgets/InvalidateWidgetReason.h"

class FSlateWindowElementList;
class SWidget;
class SWindow;
struct FGeometry;

/** Why an invalidation root was invalidated as a whole, rather than one of its widgets. */
enum class ESlateInvalidationRootReason : uint8
{
	None = 0,
	ChildOrder = 1 << 0,
	Root = 1 << 1,
	ScreenPosition = 1 << 2,
};

ENUM_CLASS_FLAGS(ESlateInvalidationRootReason)

/** Payload of FSlateCoreDelegates::OnWidgetInvalidated. */
struct FSlateWidgetInvalidatedArgs
{
	/** The invalidated widget, or the root's widget when RootReason is set. */
	const SWidget* Widget = nullptr;

	/** The widget whose change caused the invalidation, when it is not Widget itself. */
	const SWidget* Investigator = nullptr;

	/** Set when a single widget was invalidated. */
	EInvalidateWidgetReason WidgetReason = EInvalidateWidgetReason::None;

	/** Set when a whole invalidation root was invalidated. */
	ESlateInvalidationRootReason RootReason = ESlateInvalidationRootReason::None;
};

/** Payload of FSlateCoreDelegates::OnBeginWidgetPaint, valid only during the broadcast. */
struct FSlateBeginWidgetPaintArgs
{
	const SWidget& Widget;
	const FGeometry& AllottedGeometry;
};

/** Payload of FSlateCoreDelegates::OnEndWindowPaint, valid only during the broadcast. */
struct FSlateEndWindowPaintArgs
{
	const SWindow& Window;
	const FGeometry& WindowGeometry;

	/** Elements added here draw over the window's content. */
	FSlateWindowElementList& OutDrawElements;

	/** Highest layer painted so far, to be raised past anything added. */
	int32& InOutLayerId;
};

/**
 * SlateCore static widget delegates, available in every build configuration.
 * Broadcast on whichever thread paints, check IsInGameThread.
 */
struct FSlateCoreDelegates
{
	/** A widget, or an invalidation root as a whole, was invalidated. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnWidgetInvalidated, const FSlateWidgetInvalidatedArgs&);

	/** A widget is about to paint. Fires for every painted widget on every frame it paints, so keep listeners cheap. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnBeginWidgetPaint, const FSlateBeginWidgetPaintArgs&);

	/** A window painted its content and is ending its paint, so a listener can add elements drawn over it. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEndWindowPaint, const FSlateEndWindowPaintArgs&);

	/** Internal, since paint listeners run for every widget every frame and game code should not pay for that casually. */
	UE_INTERNAL static SLATECORE_API FOnWidgetInvalidated::RegistrationType& OnWidgetInvalidated();
	UE_INTERNAL static SLATECORE_API FOnBeginWidgetPaint::RegistrationType& OnBeginWidgetPaint();
	UE_INTERNAL static SLATECORE_API FOnEndWindowPaint::RegistrationType& OnEndWindowPaint();
};
