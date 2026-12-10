// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Format/NamespacedKeyUtilsC2PA.h"

#include "Containers/StringView.h"
#include "Misc/Char.h"

namespace UE::ProvenanceC2PA::NamespacedKeyUtils
{
bool IsValidLabel(FStringView InName)
{
	if (InName.IsEmpty())
	{
		return false;
	}

	bool bAtComponentStart = true;
	for (const TCHAR Character : InName)
	{
		if (bAtComponentStart)
		{
			if (!FChar::IsAlpha(Character))
			{
				return false;
			}

			bAtComponentStart = false;
			continue;
		}

		if (Character == TEXT('.'))
		{
			bAtComponentStart = true;
			continue;
		}

		if (!FChar::IsAlnum(Character) && Character != TEXT('_') && Character != TEXT('-'))
		{
			return false;
		}
	}

	// Still expecting a component means the name ended on a period, leaving an empty one.
	return !bAtComponentStart;
}
}

