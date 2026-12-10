// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SWidget;

/**
 * Lists RemoteControlLogging entries
 */
class REMOTECONTROLUI_API SRCLogger : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRCLogger)
	{}

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs);

private:
	/** Pointer to log widget */
	TSharedPtr<SWidget> LogListingWidget;
};
