// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/DMXPixelMappingOutputDMXComponent.h"

#include "Library/DMXEntityFixturePatch.h"


#if WITH_EDITOR
FLinearColor UDMXPixelMappingOutputDMXComponent::GetEditorColor() const
{
	if (bUsePatchColor)
	{
		if (const UDMXEntityFixturePatch* FixturePatch = FixturePatchRef.GetFixturePatch())
		{
			return FixturePatch->EditorColor;
		}
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	// Editor color should not be publicly accessed. However it is ok to access it here.
	return EditorColor;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}
#endif // WITH_EDITOR
