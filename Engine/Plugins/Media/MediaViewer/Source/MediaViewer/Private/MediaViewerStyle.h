// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::MediaViewer::Private
{

/**
 * Style declarations for the image widgets.
 */
class FMediaViewerStyle : public FSlateStyleSet
{
public:
	static const FName StyleName;

	static FMediaViewerStyle& Get();

private:
	FMediaViewerStyle();
	virtual ~FMediaViewerStyle() override;
};

} // UE::MediaViewer::Private
