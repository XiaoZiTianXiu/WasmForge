// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"


/**
 * Setup a locale for a given scope, the previous locale is restored on scope end.
 */
struct FDatasmithLocaleScope
{
	// Set a custom locale within this object scope
	FDatasmithLocaleScope(const TCHAR* InScopedLocale = TEXT("C"));

	// restore the captured Locale
	~FDatasmithLocaleScope();

private:
	FString SavedLocale; // Locale previously used, captured, and to be restored
	FString ScopedLocale; // Locale in use within the scope
};

