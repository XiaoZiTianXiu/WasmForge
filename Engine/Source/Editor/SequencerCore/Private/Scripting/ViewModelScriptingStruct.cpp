// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/ViewModelScriptingStruct.h"
#include "MVVM/Extensions/IOutlinerExtension.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ViewModelScriptingStruct)

FSequencerViewModelScriptingStruct::FSequencerViewModelScriptingStruct()
{
	Type = "null";
}

FSequencerViewModelScriptingStruct::FSequencerViewModelScriptingStruct(UE::Sequencer::FViewModelPtr InViewModel)
{
	if (InViewModel)
	{
		WeakViewModel = InViewModel;
		Type = InViewModel->GetTypeTable().GetTypeName();
	}
	else
	{
		Type = "null";
	}
}

FString USequencerViewModelStructExtensions::GetLabel(const FSequencerViewModelScriptingStruct& ViewModel)
{
	using namespace UE::Sequencer;

	TViewModelPtr<IOutlinerExtension> Outliner = ViewModel.WeakViewModel.ImplicitPin();
	return Outliner ? Outliner->GetLabel().ToString() : FString();
}

FString USequencerViewModelStructExtensions::GetPath(const FSequencerViewModelScriptingStruct& ViewModel)
{
	using namespace UE::Sequencer;

	TViewModelPtr<IOutlinerExtension> Outliner = ViewModel.WeakViewModel.ImplicitPin();
	return Outliner ? Outliner->GetPathName(Outliner.AsModel()) : FString();
}
