// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifndef PLATFORM_IOS
#define PLATFORM_IOS 0
#endif

#ifndef PLATFORM_MAC
#define PLATFORM_MAC 0
#endif

#if PLATFORM_IOS || PLATFORM_MAC

#import <Foundation/NSObject.h>

@interface AppleTestsRunnerHelper : NSObject

@property(readonly) int Result;

-(id)initWithArgc:(int)argc Argv:(const char*[])argv;
-(void)startTestsOnThread;

@end

#endif
