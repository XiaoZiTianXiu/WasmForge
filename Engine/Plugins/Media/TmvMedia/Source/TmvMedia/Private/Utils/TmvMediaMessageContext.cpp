// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/TmvMediaMessageContext.h"


FText FTmvMediaMessageContext::ToText() const
{
	if (Messages.IsEmpty())
	{
		return FText::GetEmpty();
	}

	return FText::Join(FText::FromString("\n"), Messages);
}
