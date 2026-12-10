// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#import <Foundation/Foundation.h>

#import "LiveLinkProvider.h"

__attribute__((visibility("default")))
@protocol LiveLinkLogDelegate

- (void) LogMessage:(NSString *)message;

@end

 
__attribute__((visibility("default")))
@interface LiveLink : NSObject

+ (void) initialize:(id<LiveLinkLogDelegate>)logDelegate;
+ (void) restart;
+ (void) shutdown;
+ (id<LiveLinkProvider> ) createProvider:(NSString *)name;

@end
