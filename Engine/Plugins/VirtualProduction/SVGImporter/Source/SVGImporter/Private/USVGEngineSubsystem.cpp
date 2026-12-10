// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGEngineSubsystem.h"
#include "Engine/Engine.h"

FOnSVGActorSplit USVGEngineSubsystem::OnSVGActorSplitDelegate;
FOnSVGShapesUpdated USVGEngineSubsystem::OnSVGShapesUpdatedDelegate;

USVGEngineSubsystem* USVGEngineSubsystem::Get()
{
	if (GEngine)
	{
		return GEngine->GetEngineSubsystem<USVGEngineSubsystem>();
	}
	return nullptr;
}
