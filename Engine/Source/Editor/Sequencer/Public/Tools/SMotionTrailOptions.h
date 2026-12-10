// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
/**
* Hold the View for the Motion Trail Options Widget
*/
#pragma once

#include "CoreMinimal.h"
#include "IDetailsView.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWidget.h"

#define UE_API SEQUENCER_API

class IDetailsView;

class SMotionTrailOptions : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SMotionTrailOptions) {}

	SLATE_END_ARGS()
	~SMotionTrailOptions() = default;

	UE_API void Construct(const FArguments& InArgs);

	TSharedPtr<IDetailsView> DetailsView;
};

#undef UE_API
