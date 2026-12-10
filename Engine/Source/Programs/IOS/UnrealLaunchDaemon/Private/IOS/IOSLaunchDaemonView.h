// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#import <UIKit/UIKit.h>
#import <OpenGLES/EAGL.h>

@interface IOSLaunchDaemonView : UIView
{
@public
    UIActivityIndicatorView*    pSpinner;
	//NSTextStorage*				pTextStorage;
}
@end


@interface IOSLaunchDaemonViewController : UIViewController
{
}
@end