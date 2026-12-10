// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "AvaLevelViewportToolbarContext.generated.h"

class SAvaLevelViewport;

UCLASS()
class UAvaLevelViewportToolbarContext : public UObject
{
	GENERATED_BODY()

public:
	UAvaLevelViewportToolbarContext() = default;

	void SetViewport(const TSharedPtr<SAvaLevelViewport>& InViewport) { ViewportWeak = InViewport; }

	TSharedPtr<SAvaLevelViewport> GetViewport() const { return ViewportWeak.Pin(); }

private:
	TWeakPtr<SAvaLevelViewport> ViewportWeak;
};
