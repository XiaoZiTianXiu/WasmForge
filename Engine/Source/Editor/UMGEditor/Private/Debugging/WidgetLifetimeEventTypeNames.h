// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Debugging/WidgetLifetimeLogTypes.h"

namespace UE::UMGEditor
{
	/** Case-insensitive inverse of LexToString(EUMGWidgetLifetimeEventType); false for an unknown name. */
	bool TryParseWidgetLifetimeEventType(const TCHAR* Text, EUMGWidgetLifetimeEventType& OutEventType);

	/** Every accepted event type name, quoted and joined, for error messages. */
	FString JoinLifetimeEventTypeNames(const TCHAR* Separator);
}
