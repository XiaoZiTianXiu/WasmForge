// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RemoteControlField.h"
#include "Widgets/SCompoundWidget.h"

class FRCRangeMapBehaviourModel;

/*
 * ~ SRCBehaviourRangeMap
 * 
 * Behaviour specific details panel for Range Mapping Behaviour.
 * Contains Input Panels which will be used to calculate and work with in the Behaviour itself.
 */
class REMOTECONTROLUI_API SRCBehaviourRangeMap : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRCBehaviourRangeMap){}

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, TSharedRef<const FRCRangeMapBehaviourModel> InBehaviourItem);

private:
	/** The Behaviour (UI Model) associated with this. */
	TWeakPtr<const FRCRangeMapBehaviourModel> RangeMapBehaviourItemWeakPtr;
};
