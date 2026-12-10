// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Styling/SlateStyle.h"


class FMediaCompositingEditorStyle
	: public FSlateStyleSet
{
public:

	/** Default constructor. */
	FMediaCompositingEditorStyle();

	/** Destructor. */
	~FMediaCompositingEditorStyle();

public:

	static FMediaCompositingEditorStyle& Get()
	{
		if (!Singleton.IsSet())
		{
			Singleton.Emplace();
		}

		return Singleton.GetValue();
	}

	static void Destroy()
	{
		Singleton.Reset();
	}

private:

	static TOptional<FMediaCompositingEditorStyle> Singleton;
};
