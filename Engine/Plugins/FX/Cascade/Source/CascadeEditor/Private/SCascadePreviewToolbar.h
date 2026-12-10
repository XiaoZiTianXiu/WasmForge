// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


/*-----------------------------------------------------------------------------
   SCascadePreviewViewportToolBar
-----------------------------------------------------------------------------*/

#include "SViewportToolBar.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class FCascadeEditor;
class SWidget;

class SCascadePreviewViewportToolBar : public SViewportToolBar
{
public:
	SLATE_BEGIN_ARGS(SCascadePreviewViewportToolBar){}
		SLATE_ARGUMENT(TWeakPtr<FCascadeEditor>, CascadePtr)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** Generates the toolbar view menu content */
	TSharedRef<SWidget> GenerateViewMenu() const;

	/** Generates the toolbar time menu content */
	TSharedRef<SWidget> GenerateTimeMenu() const;

private:
	/** The viewport that we are in */
	TWeakPtr<FCascadeEditor> CascadePtr;
};
