// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

enum class EMetaHumanPerformanceErrorCode : uint8;

/**
 * Solve-capability predicates and error formatting shared between the Performance verbs and the async result that
 * reports on them.
 *
 * These are the only members of this namespace that two translation units need, so they are the only
 * ones declared here. Everything else in that namespace stays file-local to the translation unit that uses it. The
 * definitions live in MetaHumanAnimatorScriptingPerformanceInternal.cpp.
 */
namespace UE::MetaHumanAnimatorScripting::Private
{

/** Whether the depth-based face solve is available. Depth footage cannot be processed without it. */
bool IsDepthSolveAvailable();

/** Whether the body tracker is available. Body solving is silently unavailable without it. */
bool IsBodySolveAvailable();

/**
 * Whether a stored animation control is a non-tongue facial control. Face solves emit the raw CTRL_expressions_* rig
 * controls; a tongue-only solve emits only CTRL_expressions_tongue* controls; other keys (e.g. FootContact*) are auxiliary.
 */
bool IsFacialControlName(const FString& ControlName);

/** Whether a stored face AnimationData map carries at least one facial control. Independent of current solve flags and of control values. */
bool FrameHasFacialControls(const TMap<FString, float>& AnimationData);

/**
 * A classified Performance error, "[Label] Detail NextAction". The label is the enumerator name of InErrorCode, or
 * "Name:InFieldName" when InFieldName is set, so the documented error contract and the text the caller receives
 * cannot drift apart. InFieldName names the offending parameter for InvalidParams and is empty for every other code.
 */
FString MakePerformanceError(EMetaHumanPerformanceErrorCode InErrorCode, const FString& InDetail, const FString& InNextAction, const FString& InFieldName = FString());

}
