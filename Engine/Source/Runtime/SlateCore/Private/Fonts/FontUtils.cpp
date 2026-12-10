// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Fonts/FontUtils.h"
#include "Fonts/FontProviderInterface.h"
#include "Fonts/CompositeFont.h"

namespace UE
{
	namespace Slate
	{
		bool FontUtils::IsAscentDescentOverrideEnabled(const TObjectPtr<UObject const> FontObject)
		{
			const IFontProviderInterface* FontProvider = Cast<const IFontProviderInterface>(FontObject);
			if (FontProvider && FontProvider->GetCompositeFont())
			{
				return FontProvider->GetCompositeFont()->IsAscentDescentOverrideEnabled();
			}

			return true; //Default is enabled, unless we have find an explicit disabling earlier.
		}
	}
}