// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TickableEditorObject.h"

class UObject;

namespace UE::CaptureManager
{

class FDeferredObjectDirtier : public FTickableEditorObject
{
public:
	static FDeferredObjectDirtier& Get();
	void Enqueue(TWeakObjectPtr<UObject> InObject);

	virtual void Tick(float InDeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

private:
	FDeferredObjectDirtier() = default;
	TArray<TWeakObjectPtr<UObject>> ObjectsToMarkDirty;
};

} // namespace UE::CaptureManager

