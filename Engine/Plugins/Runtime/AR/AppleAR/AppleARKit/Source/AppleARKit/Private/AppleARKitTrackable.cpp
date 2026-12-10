// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AppleARKitTrackable.h"
#include "AppleARKitTextures.h"

#if PLATFORM_IOS
#import <Metal/MTLTexture.h>
#endif

UAppleARKitEnvironmentCaptureProbe::UAppleARKitEnvironmentCaptureProbe()
	: Super()
	, ARKitEnvironmentTexture(nullptr)
{
#if SUPPORTS_ARKIT_2_0
	ARKitEnvironmentTexture = NewObject<UAppleARKitEnvironmentCaptureProbeTexture>();
	// Set the base class member since that's what gets used by the non-ARKit specific code
	EnvironmentCaptureTexture = ARKitEnvironmentTexture;
#endif
}

#if PLATFORM_IOS
void UAppleARKitEnvironmentCaptureProbe::UpdateEnvironmentCapture(const TSharedRef<FARSupportInterface , ESPMode::ThreadSafe>& InTrackingSystem, uint32 FrameNumber, double InTimestamp, const FTransform& InLocalToTrackingTransform, const FTransform& InAlignmentTransform, FVector InExtent, id<MTLTexture> InMetalTexture)
{
	Super::UpdateEnvironmentCapture(InTrackingSystem, FrameNumber, InTimestamp, InLocalToTrackingTransform, InAlignmentTransform, InExtent);
	
	check(ARKitEnvironmentTexture != nullptr);
	ARKitEnvironmentTexture->Init(InTimestamp, InMetalTexture);
}
#endif

