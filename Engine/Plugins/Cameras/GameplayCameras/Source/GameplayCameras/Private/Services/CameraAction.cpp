// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Services/CameraAction.h"

#include "Services/CameraActionEvaluator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraAction)

FCameraActionEvaluatorPtr UCameraAction::BuildEvaluator(FCameraActionEvaluatorBuilder& Builder) const
{
	using namespace UE::Cameras;
	FCameraActionEvaluator* NewEvaluator = OnBuildEvaluator(Builder);
	NewEvaluator->SetPrivateCameraAction(this);
	return NewEvaluator;
}

