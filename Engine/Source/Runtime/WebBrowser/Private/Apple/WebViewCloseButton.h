// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_IOS

#if !PLATFORM_TVOS
#import <UIKit/UIKit.h>

@interface WebViewCloseButton : UIView
@property (nonatomic, copy) void (^TapHandler)(void);

- (void)setupLayout;
- (void)showButton:(BOOL)bShow setDraggable:(BOOL)bDraggable;

@end

WebViewCloseButton* MakeCloseButton();
#endif

#endif
