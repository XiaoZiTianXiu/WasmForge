// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BakingAnimationKeySettings.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "UObject/StructOnScope.h"

class ISequencer;
class IStructureDetailsView;
class SWindow;

#define UE_API LEVELSEQUENCEEDITOR_API

DECLARE_DELEGATE_RetVal_OneParam(FReply, SLevelSequenceBakeTransformOnBake, FBakingAnimationKeySettings);

/** Widget that displays bake options for baking transforms */
class SLevelSequenceBakeTransform : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SLevelSequenceBakeTransform)
		: _Sequencer(nullptr)
		{
		}
		SLATE_ARGUMENT(ISequencer*, Sequencer)
		SLATE_ARGUMENT(FBakingAnimationKeySettings, Settings)
		SLATE_EVENT(SLevelSequenceBakeTransformOnBake, OnBake)
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs);
	virtual ~SLevelSequenceBakeTransform() override = default;

	UE_API FReply OpenDialog(bool bModal = true);
	void CloseDialog();

private:

	//used for setting up the details
	TSharedPtr<TStructOnScope<FBakingAnimationKeySettings>> Settings;

	ISequencer* Sequencer;

	TWeakPtr<SWindow> DialogWindow;
	TSharedPtr<IStructureDetailsView> DetailsView;
};

#undef UE_API
