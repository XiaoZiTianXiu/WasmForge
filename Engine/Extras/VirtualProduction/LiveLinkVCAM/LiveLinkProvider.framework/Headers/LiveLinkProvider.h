// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#import <Foundation/Foundation.h>
#import <simd/simd.h>

@protocol LiveLinkProvider <NSObject>

- (void)addCameraSubject:(NSString *)subjectName;
- (void)removeCameraSubject:(NSString *)subjectName;

- (void)updateSubject:(NSString *)subjectName withTransform:(simd_float4x4)xform;
- (void)updateSubject:(NSString *)subjectName withTransform:(simd_float4x4)xform atTime:(double)time;

@end

