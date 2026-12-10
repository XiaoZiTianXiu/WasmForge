// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
//  AppDelegate.h
//  FrameworkWrapper
//
//  Created by Ryan West on 6/13/19.
//

#import <UIKit/UIKit.h>

#include "UnrealView.h"

#if CAN_USE_UE && __cplusplus
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Weverything"

    #include "PreIOSEmbeddedView.h"
    #include "IOS/IOSAppDelegate.h"

    #pragma clang diagnostic pop
#else
    // Stub class to inherit from in a non-UE context
    @interface IOSAppDelegate : NSObject
        - (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions;
        - (void)handleWillResignActive;
        - (void)handleDidEnterBackground;
        - (void)handleWillEnterForeground;
        - (void)handleDidBecomeActive;
    @end
#endif // CAN_USE_UE


@interface AppDelegate : IOSAppDelegate <UIApplicationDelegate>
@end

// Named by UISceneDelegateClassName in Info.plist. Apps built with the iOS 27 SDK or later must use the UIScene life cycle
// (TN3187), so UIKit sends foreground/background events here rather than to AppDelegate, and creates the window
// from the Main storyboard.
@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@end

