// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneViewExtension.h"

class UGeometryMaskSubsystem;
class UGeometryMaskCanvas;

class FGeometryMaskSceneViewExtension
	: public FWorldSceneViewExtension
{
public:
	FGeometryMaskSceneViewExtension(const FAutoRegister& AutoRegister, UWorld* InWorld);

	// ~Begin ISceneViewExtension
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;
	// ~End ISceneViewExtension

private:
	TWeakObjectPtr<UGeometryMaskSubsystem> GeometryMaskSubsystemWeak;
};
