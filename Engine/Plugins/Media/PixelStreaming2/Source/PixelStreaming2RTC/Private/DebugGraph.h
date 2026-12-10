// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CanvasTypes.h"
#include "Containers/Array.h"

namespace UE::PixelStreaming2
{
	class FDebugGraph
	{
	public:
		FDebugGraph(FName InName, int InSamples, float InMinRange, float InMaxRange, float InRefValue = 0.0f);
		FDebugGraph(const FDebugGraph& Other);
		~FDebugGraph() = default;

		void AddValue(float InValue);
		void Draw(FCanvas* Canvas, FVector2D Position, FVector2D Size) const;

	private:
		void AddValueInternal(float InValue);

	private:
		FName Name;
		int	  MaxSamples = 0;
		float MinRange = 0.0f;
		float MaxRange = 0.0f;
		float RefValue = 0.0f;

		float		  Sum = 0;
		TArray<float> Values;
		TArray<float> AvgValues;
		int			  InsertIndex = 0;
		int			  BufferedValues = 0;
		bool		  bFirstValue = true;

		mutable FCriticalSection CriticalSection;
	};
} // namespace UE::PixelStreaming2
