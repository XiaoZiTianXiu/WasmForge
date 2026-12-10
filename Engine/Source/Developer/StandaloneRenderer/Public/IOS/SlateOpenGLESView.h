// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <GLKit/GLKit.h>

@interface SlateOpenGLESView : GLKView

@property(retain) EAGLContext* Context;

@end

@interface SlateOpenGLESViewController : UIViewController

@end
