// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
//  AppDelegate.m
//  FrameworkWrapper
//
//  Created by Ryan West on 6/13/19.
//

#import "AppDelegate.h"
#import "UnrealView.h"

#if !CAN_USE_UE || !__cplusplus
    // Stub class to inherit from in a non-UE context
    @implementation IOSAppDelegate
        - (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions { return YES; }
        - (void)handleWillResignActive {}
        - (void)handleDidEnterBackground {}
        - (void)handleWillEnterForeground {}
        - (void)handleDidBecomeActive {}
    @end
#endif // !CAN_USE_UE

@implementation AppDelegate

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions
{
    [super application:application didFinishLaunchingWithOptions:launchOptions];

    return YES;
}

@end

static AppDelegate* GetAppDelegate()
{
    return (AppDelegate*)[UIApplication sharedApplication].delegate;
}

@implementation SceneDelegate

@synthesize window = _window;

- (void)dealloc
{
    [_window release];
    [super dealloc];
}

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)connectionOptions
{
#if CAN_USE_UE && __cplusplus
    // UIKit no longer gives the app delegate the window once the app uses scenes, but Unreal reads the window and
    // starting orientation from it
    AppDelegate* Delegate = GetAppDelegate();
    Delegate.Window = self.window;
    Delegate.InterfaceOrientation = ((UIWindowScene*)scene).interfaceOrientation;
    Delegate.bDeviceInPortraitMode = UIInterfaceOrientationIsPortrait(Delegate.InterfaceOrientation);

    if (connectionOptions.URLContexts.count > 0)
    {
        [self scene:scene openURLContexts:connectionOptions.URLContexts];
    }

#if WITH_IOS_UNIVERSAL_LINKS
    for (NSUserActivity* Activity in connectionOptions.userActivities)
    {
        [Delegate handleContinueUserActivity:Activity];
    }
#endif
#endif // CAN_USE_UE
}

- (void)sceneDidBecomeActive:(UIScene *)scene
{
    [GetAppDelegate() handleDidBecomeActive];
}

- (void)sceneWillResignActive:(UIScene *)scene
{
    [GetAppDelegate() handleWillResignActive];
}

- (void)sceneWillEnterForeground:(UIScene *)scene
{
    [GetAppDelegate() handleWillEnterForeground];
    [UnrealContainerView WakeUpUnreal];
}

- (void)sceneDidEnterBackground:(UIScene *)scene
{
    [GetAppDelegate() handleDidEnterBackground];
    [UnrealContainerView AllowUnrealToSleep];
}

#if CAN_USE_UE && __cplusplus
- (void)scene:(UIScene *)scene openURLContexts:(NSSet<UIOpenURLContext *> *)URLContexts
{
    AppDelegate* Delegate = GetAppDelegate();
    for (UIOpenURLContext* Context in URLContexts)
    {
        [Delegate handleOpenURL:Context.URL sourceApplication:Context.options.sourceApplication annotation:Context.options.annotation];
    }
}

#if WITH_IOS_UNIVERSAL_LINKS
- (void)scene:(UIScene *)scene continueUserActivity:(NSUserActivity *)userActivity
{
    [GetAppDelegate() handleContinueUserActivity:userActivity];
}
#endif
#endif // CAN_USE_UE

@end
