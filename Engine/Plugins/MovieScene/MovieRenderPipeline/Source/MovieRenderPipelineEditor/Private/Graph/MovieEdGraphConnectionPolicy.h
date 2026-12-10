// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConnectionDrawingPolicy.h"

class UMoviePipelineEdGraph;
struct FConnectionParams;

/** Connection drawing policy for the render graph. */
class FMovieEdGraphConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
	FMovieEdGraphConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float ZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj);
	
	//~ FMovieGraphConnectionDrawingPolicy interface 
	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, /*inout*/ FConnectionParams& Params) override;
	//~ End FMovieGraphConnectionDrawingPolicy interface

private:
	UMoviePipelineEdGraph* MovieEdGraph;
};