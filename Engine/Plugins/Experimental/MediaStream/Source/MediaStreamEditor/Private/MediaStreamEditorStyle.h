// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Implements the visual style of the media plate editor UI.
 */
class FMediaStreamEditorStyle : public FSlateStyleSet
{
public:
	/** Default constructor. */
	FMediaStreamEditorStyle();

	 /** Destructor. */
	~FMediaStreamEditorStyle();

	static TSharedRef<FMediaStreamEditorStyle> Get()
	{
		static TSharedPtr<FMediaStreamEditorStyle> Singleton;

		if (!Singleton.IsValid())
		{
			Singleton = MakeShareable(new FMediaStreamEditorStyle);
		}

		return Singleton.ToSharedRef();
	}
};
