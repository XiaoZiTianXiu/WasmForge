// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rendering/RenderingPolicy.h"
#include "Rendering/SlateRenderer.h"

/* FSlateRenderingPolicy interface
 *****************************************************************************/

TSharedRef<class FSlateFontCache> FSlateRenderingPolicy::GetFontCache() const
{
	return FontServices->GetFontCache();
}

TSharedRef<class FSlateFontServices> FSlateRenderingPolicy::GetFontServices() const
{
	return FontServices;
}
