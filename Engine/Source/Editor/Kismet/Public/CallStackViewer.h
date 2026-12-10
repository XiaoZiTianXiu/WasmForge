// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "UObject/NameTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FTabManager;
struct FFrame;

namespace CallStackViewer
{
	void KISMET_API UpdateDisplayedCallstack(TArrayView<const FFrame* const> ScriptStack);
	FName GetTabName();
	void RegisterTabSpawner(FTabManager& TabManager);
}
