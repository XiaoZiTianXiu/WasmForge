// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Dom/JsonObject.h"
#include "Misc/EnumClassFlags.h"
#include "Templates/SharedPointer.h"

class UKimodoSettings;
struct FAnimGenOfflineWorkerStatus;

namespace UE::Kimodo::Scripting
{
	// Bits the Kimodo worker publishes next to a loaded model state. They describe what is really in memory.
	// Must match KIMODO_MODEL_DETAIL_* in kimodo_generate.py.
	enum class EKimodoModelDetailFlags : int32
	{
		None = 0,

		// The diffusion model sits on a CUDA device. Unset means the CPU.
		ModelOnGpu = 1 << 0,

		// The text encoder is in memory.
		TextEncoderLoaded = 1 << 1,

		// The text encoder encodes on a CUDA device. Unset means the CPU.
		TextEncoderOnGpu = 1 << 2,

		// The text encoder rests in system memory and visits the GPU only to encode.
		TextEncoderParked = 1 << 3,

		// The text encoder weights are 4 bit quantized. Unset means full precision.
		TextEncoderNf4 = 1 << 4,

		// The last generation request asked for prompt encodings. The three bits below describe that request.
		LastRequestEncodedPrompts = 1 << 5,

		// The text encoder really ran for at least one prompt of the last request.
		LastRequestRanTextEncoder = 1 << 6,

		// That run happened on a CUDA device. Unset next to the bit above means the CPU.
		LastRequestTextEncoderOnGpu = 1 << 7,

		// At least one prompt of the last request came from the prompt encoding cache instead of the text encoder.
		LastRequestUsedEncodingCache = 1 << 8,

		// The worker could not read where the text encoder weights rest. The device, storage and parked bits then mean nothing.
		TextEncoderPlacementUnknown = 1 << 9,

		// The worker could not read the precision of the text encoder. The 4 bit flag then means nothing.
		TextEncoderPrecisionUnknown = 1 << 10,

		// The text encoder ran for the last request, but the device of its result could not be read.
		LastRequestDeviceUnknown = 1 << 11,

		// The worker could not read the device of the diffusion model. The model on GPU flag then means nothing.
		ModelDeviceUnknown = 1 << 12,
	};
	ENUM_CLASS_FLAGS(EKimodoModelDetailFlags);

	// Adds the devices, precision and idle timeout the next load uses with these settings as fields of Target.
	void AddConfiguredModelJson(const UKimodoSettings& Settings, FJsonObject& Target);

	// Builds the GetModelStatus result from the model state and detail flags the worker reported, and from the settings.
	TSharedRef<FJsonObject> MakeModelStatusJson(const FAnimGenOfflineWorkerStatus& WorkerStatus, const UKimodoSettings& Settings);
}
