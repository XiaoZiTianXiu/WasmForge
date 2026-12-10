// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if PLATFORM_MAC

#include "../../../Launch/Public/Mac/UEAppDelegate.h"

void KickoffEngine();

#else // mobile 

// define this so we disable C++ etc bits swift doesn't beed
#define SWIFT_IMPORT
#include "../../../ApplicationCore/Public/IOS/IOSAppDelegate.h"
#include "../../../ApplicationCore/Public/IOS/IOSView.h"

#endif


// setup the kickoff function
#if PLATFORM_VISIONOS

#import <CompositorServices/CompositorServices.h>
void KickoffWithCompositingLayer(CP_OBJECT_cp_layer_renderer* Layer);

#else

void KickoffEngine();
#endif
