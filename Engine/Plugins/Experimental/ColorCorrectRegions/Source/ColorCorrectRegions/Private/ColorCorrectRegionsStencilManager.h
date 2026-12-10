// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ColorCorrectRegion.h"
#include "GameFramework/Actor.h"


class FColorCorrectRegionsStencilManager
{
public:
		static void AssignStencilNumberToActorForSelectedRegion(UWorld* CurrentWorld, AColorCorrectRegion* Region, TSoftObjectPtr<AActor> ActorToAssignStencilTo, bool bIgnoreUserNotifications, bool bSoftAssign);
		static void RemoveStencilNumberForSelectedRegion(UWorld* CurrentWorld, AColorCorrectRegion* Region);
		static void OnCCRRemoved(UWorld* CurrentWorld, AColorCorrectRegion* Region);
		static void ClearInvalidActorsForSelectedRegion(AColorCorrectRegion* Region);
		static void AssignStencilIdsToAllActorsForCCR(UWorld* CurrentWorld, AColorCorrectRegion* Region, bool bIgnoreUserNotifications, bool bSoftAssign);
		static void CleanActor(AActor* Actor);

		/** Runs over all actors assigned to the selected Region and makes sure that Stencil Ids match the ones assigned to it. */
		static void CheckAssignedActorsValidity(AColorCorrectRegion* Region);
};