// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FixedSampledSequenceView.h"

class IFixedSampledSequenceViewReceiver
{
public:
	virtual ~IFixedSampledSequenceViewReceiver() = default;

	
	// Receives and handles a sequence view. 
	// 
	// @param InView Received view for a Fixed Sampled Sequence
	// @param FirstSampleIndex the index of the first sample shown by the view	
	virtual void ReceiveSequenceView(const FFixedSampledSequenceView InView, const uint32 FirstSampleIndex = 0) = 0;
};