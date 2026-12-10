// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AbstractSessionHistoryController.h"
#include "SSessionHistory.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#define UE_API CONCERTSHAREDSLATE_API

/** Shows a SSessionHistory widget - keeping alive the controller as long as this widget lives. Useful for closeable tabs. */
class SSessionHistoryWrapper : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SSessionHistoryWrapper) {}
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, TSharedRef<FAbstractSessionHistoryController> InController);

private:

	/** Manages SessionHistory */
	TSharedPtr<FAbstractSessionHistoryController> Controller;
};

#undef UE_API
