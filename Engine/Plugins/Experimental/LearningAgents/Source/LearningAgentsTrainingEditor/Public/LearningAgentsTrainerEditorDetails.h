// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h"

#define UE_API LEARNINGAGENTSTRAININGEDITOR_API

/** Details customization for the flow matching learning trainer */
class FLearningAgentsTrainerEditorDetails : public IDetailCustomization
{
public:
	UE_API static TSharedRef<IDetailCustomization> MakeInstance();
	UE_API virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	TArray<TWeakObjectPtr<UObject>> EditedObjects;
	FReply OnRunClicked();
	FReply OnStopClicked();
	FReply OnExportAllClicked();
	FReply OnExportNetworksClicked();
	FReply OnExportReplayBuffersClicked();
	FReply OnExportTrainerConfigClicked();
};

#undef UE_API
