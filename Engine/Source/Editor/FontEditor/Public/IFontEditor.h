// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Toolkits/AssetEditorToolkit.h"

class UFont;

/*-----------------------------------------------------------------------------
   IFontEditor
-----------------------------------------------------------------------------*/

class IFontEditor : public FAssetEditorToolkit
{
public:
	/** Returns the font asset being inspected by the font editor */
	virtual UFont* GetFont() const = 0;

	/** Assigns a font texture object to the page properties control when a new page is selected */
	virtual void SetSelectedPage(int32 PageIdx) = 0;

	/** Refresh the preview viewport */
	virtual void RefreshPreview() = 0;
};


