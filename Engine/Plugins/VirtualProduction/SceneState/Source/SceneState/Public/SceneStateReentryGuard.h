// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FSceneStateExecutionContext;

namespace UE::SceneState
{

class FReentryHandle
{
	friend struct FReentryGuard;
	mutable bool bValue = false;
};

/** Ensures no reentry in a given scope */
struct FReentryGuard
{
	explicit FReentryGuard(const FReentryHandle& InCurrent, const FSceneStateExecutionContext& InContext);

	~FReentryGuard();

	bool IsReentry() const;

private:
	/** Reference to the handle that is used to monitor reentry */
	const FReentryHandle& Reference;

	/** Original value prior to this guard's construction. Used to restore the reference when this object destroys */
	FReentryHandle Original;
};

} // UE::SceneState
