// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/SequencerModuleScriptingLayer.h"
#include "Scripting/SequencerModuleOutlinerScriptingObject.h"

#include "MVVM/ViewModels/OutlinerViewModel.h"
#include "MVVM/ViewModels/EditorViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequencerModuleScriptingLayer)

void USequencerModuleScriptingLayer::Initialize(TSharedPtr<UE::Sequencer::FEditorViewModel> InViewModel)
{
	Outliner = NewObject<USequencerModuleOutlinerScriptingObject>(this, "Outliner");
	Outliner->Initialize(InViewModel->GetOutliner());
}

USequencerModuleOutlinerScriptingObject* USequencerModuleScriptingLayer::GetOutliner()
{
	return Cast<USequencerModuleOutlinerScriptingObject>(Outliner);
}
