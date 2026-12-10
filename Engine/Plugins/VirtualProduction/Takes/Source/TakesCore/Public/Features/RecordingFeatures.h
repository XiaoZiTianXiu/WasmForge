// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IRecorderFeature.h"

#define UE_API TAKESCORE_API

namespace UE::RecordFeatures
{

/**
 * Experimental class to easily check and get features for recording.
 *
 * This is highly experimental and subject to change or removal without notice or warning.
 * This is for internal use only.
 */
class UE_EXPERIMENTAL(5.8, "This is an experimental class and should only be used internally. Subject to change or removal.") FRecordingFeatures
{
public:
	/** Gets if the Recorder Feature is available. */
	UE_API static bool IsRecorderFeatureAvailable();

	/** Gets the Recorder Feature implementation, or nullptr if it is not available. */
	UE_API static IRecorderFeature* GetRecorderFeature();
};

} // namespace UE::RecordFeatures

#undef UE_API
