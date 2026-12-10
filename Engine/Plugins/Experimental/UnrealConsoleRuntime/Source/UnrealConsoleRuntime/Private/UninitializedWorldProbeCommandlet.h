// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "UObject/ObjectMacros.h"

#include "UninitializedWorldProbeCommandlet.generated.h"

/**
 * Reports what a map package loaded into a host that never constructs GEngine can actually do.
 *
 * Exists because the questions it answers are not reachable from a scripted driver: UWorld::SpawnActor
 * and UWorld::InitWorld are not UFUNCTIONs, and the world and level state that explains their behaviour
 * is either unreflected or refused as protected by UE Python. It reports through UE_LOGF with a "PROBE|"
 * prefix and flushes every line, because several of these calls can fault and unflushed output would
 * take the preceding results with it.
 *
 * What it measures:
 *   - world and level state: initialization, world type, level list, persistent level, owning world
 *   - actor enumeration two ways, TActorIterator against PersistentLevel::Actors.Num(), with and
 *     without EActorIteratorFlags::OnlyActiveLevels, since the two disagreeing is the whole point
 *   - SpawnActor, reporting the spawned actor's identity - array membership, GUID, component
 *     registration, world against relative location - rather than only whether the call returned
 *   - a second enumeration after the spawn, matching the spawned actor by identity, because a grader
 *     iterating after the agent creates something is the case that actually occurs
 *   - InitWorld, which is expected to fault; the flush-per-line is what makes that legible
 *
 * Switches:
 *   -Map=<package>    map package to load; defaults to /Engine/Maps/Templates/Template_Default
 *   -ClearGIsEditor   clear GIsEditor around SpawnActor and InitWorld, reproducing the workaround used
 *                     before the LevelActor.cpp GEngine guard, so both paths compare from one build
 *   -SkipSpawnActor   record state only; do not call SpawnActor
 *   -TestInitWorld    additionally call UWorld::InitWorld and re-read the state afterwards
 *   -MinimalInit      with -TestInitWorld, disable the optional init stages via FWorldInitializationValues
 *   -Sweep            additionally run the cheap-capability sweep: class defaults, Modify against the
 *                     package dirty flag, soft object paths, the asset compile barrier, SetStaticMesh and
 *                     SetMaterial returns against actual state, component attachment,
 *                     ULevel::TryAddActorToList, ImageWrapper load, FinishSpawning and DestroyActor.
 *                     Runs last, because the last two may fault.
 */
UCLASS()
class UUninitializedWorldProbeCommandlet : public UCommandlet
{
	GENERATED_BODY()

private:
	virtual int32 Main(const FString& Params) override;
};
