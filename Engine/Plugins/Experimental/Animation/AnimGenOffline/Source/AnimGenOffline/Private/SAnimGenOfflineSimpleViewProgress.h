// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineProgressSmoothing.h"
#include "Templates/SharedPointer.h"
#include "Widgets/SLeafWidget.h"

class ISequencer;

namespace UE::AnimGenOffline
{
	class SAnimGenOfflineSimpleViewProgress : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAnimGenOfflineSimpleViewProgress) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedRef<ISequencer> InSequencer);
		virtual void Tick(const FGeometry& AllottedGeometry, double CurrentTime, float DeltaTime) override;
		virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	private:
		EActiveTimerReturnType KeepRepainting(double CurrentTime, float DeltaTime);

		TWeakPtr<ISequencer> WeakSequencer;
		TSharedPtr<FActiveTimerHandle> ActiveTimer;
		FAnimGenOfflineProgressSmoothing ProgressSmoothing;
		float DisplayedProgress = 0.0f;
		bool bGenerating = false;
	};
}
