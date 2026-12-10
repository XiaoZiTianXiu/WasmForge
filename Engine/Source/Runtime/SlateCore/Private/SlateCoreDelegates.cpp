// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateCoreDelegates.h"
#include "SlateCoreDelegatesPrivate.h"

FSlateCoreDelegates::FOnWidgetInvalidated::RegistrationType& FSlateCoreDelegates::OnWidgetInvalidated()
{
	return UE::SlateCore::Private::OnWidgetInvalidatedDelegate;
}

FSlateCoreDelegates::FOnBeginWidgetPaint::RegistrationType& FSlateCoreDelegates::OnBeginWidgetPaint()
{
	return UE::SlateCore::Private::OnBeginWidgetPaintDelegate;
}

FSlateCoreDelegates::FOnEndWindowPaint::RegistrationType& FSlateCoreDelegates::OnEndWindowPaint()
{
	return UE::SlateCore::Private::OnEndWindowPaintDelegate;
}
