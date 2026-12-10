// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOS/IOSSceneDelegate.h"
#include "IOS/IOSAppDelegate.h"
#include "IOS/IOSView.h"

extern bool GShowSplashScreen;

// UIKit can disconnect a background scene to reclaim memory while the process keeps running (for example with
// background audio), then connect a new scene when the app returns. The engine keeps running across that, so only
// the first connection starts it up. A scene is always backgrounded before it disconnects, so the disconnect itself
// needs no handling.
static bool GHasConnectedScene = false;

@implementation IOSSceneDelegate

@synthesize window = _window;

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)connectionOptions
{
	if (![scene isKindOfClass:[UIWindowScene class]])
	{
		return;
	}

	UIWindowScene* WindowScene = (UIWindowScene*)scene;
	IOSAppDelegate* AppDelegate = [IOSAppDelegate GetDelegate];

	const bool bIsReconnect = GHasConnectedScene;
	GHasConnectedScene = true;

#if !BUILD_EMBEDDED_APP
	if (bIsReconnect)
	{
		// Detach the engine's view controller, which owns the Metal view, from the old window so it can move
		// to the new one
		AppDelegate.Window.rootViewController = nil;
	}
#endif

	self.window = [[UIWindow alloc] initWithWindowScene:WindowScene];
	[self.window makeKeyAndVisible];

	// Mirror the window onto the app delegate so existing engine code paths that read
	// [IOSAppDelegate GetDelegate].Window (notably FAppEntry::PreInit, IOSView, FIOSApplication)
	// keep working without modification.
	AppDelegate.Window = self.window;
	[AppDelegate CacheScreenProperties];

#if !PLATFORM_TVOS && !PLATFORM_VISIONOS
	[AppDelegate ApplyFullScreenSizeRestrictions];
#endif

#if !PLATFORM_TVOS
	// Not re-seeded on reconnect, so didRotate: and the view's layout pass still see any difference between the
	// new scene's orientation and the one the engine last laid out for.
	if (!bIsReconnect)
	{
		AppDelegate.InterfaceOrientation = [WindowScene interfaceOrientation];
		AppDelegate.bDeviceInPortraitMode = UIInterfaceOrientationIsPortrait(AppDelegate.InterfaceOrientation);
	}
#endif

#if !BUILD_EMBEDDED_APP
	if (bIsReconnect)
	{
		self.window.rootViewController = AppDelegate.IOSController;
	}
	else
	{
		[self StartEngine:AppDelegate];
	}
#endif

	// Forward any URL contexts that arrived as part of the scene connection (cold-launch deep link).
	if (connectionOptions.URLContexts.count > 0)
	{
		[self scene:scene openURLContexts:connectionOptions.URLContexts];
	}

#if WITH_IOS_UNIVERSAL_LINKS
	for (NSUserActivity* Activity in connectionOptions.userActivities)
	{
		[AppDelegate handleContinueUserActivity:Activity];
	}
#endif
}

#if !BUILD_EMBEDDED_APP
- (void)StartEngine:(IOSAppDelegate*)AppDelegate
{
	FAppEntry::PreInit(AppDelegate, [UIApplication sharedApplication]);

#if !PLATFORM_VISIONOS
	UIStoryboard *storyboard = [UIStoryboard storyboardWithName:@"LaunchScreen" bundle:nil];
	if (storyboard != nil)
	{
		AppDelegate.viewController = [storyboard instantiateViewControllerWithIdentifier:@"LaunchScreen"];
		AppDelegate.viewController.view.tag = 200;
		[self.window addSubview:AppDelegate.viewController.view];
		GShowSplashScreen = true;
	}
	else
#endif
	{
		GShowSplashScreen = false;
	}

	AppDelegate.timer = [NSTimer scheduledTimerWithTimeInterval:0.05f target:AppDelegate selector:@selector(timerForSplashScreen) userInfo:nil repeats:YES];

	[AppDelegate StartGameThread];

	AppDelegate.CommandLineParseTimer = [NSTimer scheduledTimerWithTimeInterval:0.01f target:AppDelegate selector:@selector(NoUrlCommandLine) userInfo:nil repeats:NO];
}
#endif

- (void)sceneDidBecomeActive:(UIScene *)scene
{
	[[IOSAppDelegate GetDelegate] handleDidBecomeActive];
}

- (void)sceneWillResignActive:(UIScene *)scene
{
	[[IOSAppDelegate GetDelegate] handleWillResignActive];
}

- (void)sceneWillEnterForeground:(UIScene *)scene
{
	[[IOSAppDelegate GetDelegate] handleWillEnterForeground];
}

- (void)sceneDidEnterBackground:(UIScene *)scene
{
	[[IOSAppDelegate GetDelegate] handleDidEnterBackground];
}

#if !PLATFORM_TVOS && !PLATFORM_VISIONOS
#if defined(__IPHONE_26_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_26_0
- (void)windowScene:(UIWindowScene *)windowScene didUpdateEffectiveGeometry:(UIWindowSceneGeometry *)previousEffectiveGeometry
{
	// Fold, unfold and moves to another screen resize the scene without a device rotation, and need not reach the view
	// controller when the point size stays the same
	[[IOSAppDelegate GetDelegate] SyncToSceneGeometry];
}
#endif

// Deprecated iOS26 - suppress warning if deployment target >= iOS26; it is the only geometry callback before iOS 26
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-implementations"
- (void)windowScene:(UIWindowScene *)windowScene didUpdateCoordinateSpace:(id<UICoordinateSpace>)previousCoordinateSpace interfaceOrientation:(UIInterfaceOrientation)previousInterfaceOrientation traitCollection:(UITraitCollection *)previousTraitCollection
{
	[[IOSAppDelegate GetDelegate] SyncToSceneGeometry];
}
#pragma clang diagnostic pop

#if defined(__IPHONE_27_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_27_0
- (UIInterfaceOrientationMask)supportedInterfaceOrientationsForWindowScene:(UIWindowScene *)windowScene
{
	// Replaces UISupportedInterfaceOrientations for the scene on iOS 27; kept in step with the view controller so
	// orientations set at runtime from Blueprint apply at scene level too
	IOSAppDelegate* AppDelegate = [IOSAppDelegate GetDelegate];
	if (AppDelegate.IOSController != nil)
	{
		return [AppDelegate.IOSController supportedInterfaceOrientations_Internal];
	}
	return [AppDelegate application:[UIApplication sharedApplication] supportedInterfaceOrientationsForWindow:AppDelegate.Window];
}
#endif
#endif // !PLATFORM_TVOS && !PLATFORM_VISIONOS

- (void)scene:(UIScene *)scene openURLContexts:(NSSet<UIOpenURLContext *> *)URLContexts
{
	IOSAppDelegate* AppDelegate = [IOSAppDelegate GetDelegate];
	for (UIOpenURLContext* Context in URLContexts)
	{
		[AppDelegate handleOpenURL:Context.URL
				sourceApplication:Context.options.sourceApplication
						annotation:Context.options.annotation];
	}
}

#if WITH_IOS_UNIVERSAL_LINKS
- (void)scene:(UIScene *)scene continueUserActivity:(NSUserActivity *)userActivity
{
	[[IOSAppDelegate GetDelegate] handleContinueUserActivity:userActivity];
}
#endif

@end
