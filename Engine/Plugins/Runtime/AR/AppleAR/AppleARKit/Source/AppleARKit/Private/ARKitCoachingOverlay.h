// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AppleARKitAvailability.h"

#if SUPPORTS_ARKIT_3_0
#include <ARKit/ARKit.h>

@interface FARKitCoachingOverlay : NSObject<ARCoachingOverlayViewDelegate>
{
}

- (id)initWithAppleARKitSystem:(class FAppleARKitSystem*)InAppleARKitSystem;

- (void)setARSession:(ARSession*)InARSession;

- (void)addToRootView;
@end

#endif
