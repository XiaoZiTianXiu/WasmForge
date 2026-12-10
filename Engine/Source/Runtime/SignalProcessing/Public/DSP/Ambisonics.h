// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"

namespace Audio
{
	SIGNALPROCESSING_API void EncodeMonoAmbisonicMixIn(TArrayView<const float> Src, TArrayView<float*> Dst, TArrayView<const float> AmbisonicGains);
	SIGNALPROCESSING_API void DecodeMonoAmbisonicMixIn(TArrayView<const float*> Src, TArrayView<float> Dst, TArrayView<const float> AmbisonicGains);
}