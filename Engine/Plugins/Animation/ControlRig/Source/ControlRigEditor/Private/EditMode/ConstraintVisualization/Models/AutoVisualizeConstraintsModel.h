// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"
#include "HAL/Platform.h"
#include "UObject/UnrealType.h"

class UControlRigEditModeSettings;
class UObject;
enum class EConstraintsManagerNotifyType;

namespace UE::ControlRigEditor
{
class FConstraintVisualizationModel;

/**
 * Decides what should be visualized.
 * For now, it causes every transform constraint in the current world into the FConstraintVisualizationModel.
 */
class FAutoVisualizeConstraintsModel : public FNoncopyable
{
public:
	
	explicit FAutoVisualizeConstraintsModel(FConstraintVisualizationModel& InModel UE_LIFETIMEBOUND);
	~FAutoVisualizeConstraintsModel();

private:

	FConstraintVisualizationModel& Model;

	/** Whether a deferred RefreshAllConstraints is already scheduled, so a burst of notifications coalesces into one rebuild. */
	bool bRefreshRequested = false;

	/** @return Whether visualization logic should run. */
	bool ShouldVisualize() const;
	
	void OnConstraintsManagerNotify(EConstraintsManagerNotifyType InNotifyType, UObject* InObject);

	/** Schedules RefreshAllConstraints to run once at the end of the frame. */
	void RequestRefreshAllConstraintsAtEndOfFrame();
	/** Clears the model and re-adds every transform constraint currently in the world. */
	void RefreshAllConstraints();
	
	
	/** Invoked when the settings object changes. */
	void OnSettingChanged(const UControlRigEditModeSettings*) { RequestRefreshAllConstraintsAtEndOfFrame(); }
};
}
