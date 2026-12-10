// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"
#include "Delegates/Delegate.h"

class FEditorViewportClient;
class HHitProxy;
struct FViewportClick;

namespace UE::ControlRigEditor
{
class FConstraintVisualizationModel;

DECLARE_MULTICAST_DELEGATE(FOnConstraintClicked);

/** Handles input for the constraint visualization, such as clicking a drawn constraint. */
class FConstraintVisualizationView : public FNoncopyable
{
public:

	explicit FConstraintVisualizationView(FConstraintVisualizationModel& InModel UE_LIFETIMEBOUND);

	/** @return Whether the click hit a constraint visualization and was therefore handled. */
	bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* InHitProxy, const FViewportClick& InClick);

	/** Broadcast after a click highlights a constraint. Subscribers query the model for the current highlight state. */
	FOnConstraintClicked& OnConstraintClicked() { return OnConstraintClickedEvent; }

private:

	FConstraintVisualizationModel& Model;

	FOnConstraintClicked OnConstraintClickedEvent;
};
}
