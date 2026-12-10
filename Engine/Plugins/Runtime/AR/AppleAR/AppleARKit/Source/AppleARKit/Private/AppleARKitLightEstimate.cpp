// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// AppleARKit
#include "AppleARKitLightEstimate.h"


#if SUPPORTS_ARKIT_1_0

FAppleARKitLightEstimate::FAppleARKitLightEstimate( ARLightEstimate* InARLightEstimate )
: bIsValid( InARLightEstimate != nullptr )
, AmbientIntensity( InARLightEstimate != nullptr ? InARLightEstimate.ambientIntensity : 0.0f )
, AmbientColorTemperatureKelvin( InARLightEstimate != nullptr ? InARLightEstimate.ambientColorTemperature : 0.0f )
{

}

#endif
