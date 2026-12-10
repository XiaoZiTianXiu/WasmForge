// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace SourceControlProviders
{
	/** Returns the default SourceControl provider name, which is the one indicating 'disabled'. */
	static const TCHAR* GetDefaultProviderName()
	{
		return TEXT("None");
	}

	/** Returns the old URC SourceControl provider name */
	static const TCHAR* GetLegacyUrcProviderName()
	{
		return TEXT("Unreal Revision Control");
	}	
	
	/** Returns the old Skein SourceControl provider name */
    static const TCHAR* GetLegacySkeinProviderName()
	{
		return TEXT("Skein");
	}

	/** Returns the Perforce SourceControl provider name */
	static const TCHAR* GetPerforceProviderName()
	{
		return TEXT("Perforce");
	}

	/** Returns the Lore SourceControl provider name */
	static const TCHAR* GetLoreProviderName()
	{
		return TEXT("Lore");
	}
}