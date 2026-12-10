// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Views/SListView.h"

class IDetailsView;
class SCompoundWidget;
class UObject;
class USequenceRecordingBase;

class ISequenceRecorderExtender : public TSharedFromThis<ISequenceRecorderExtender>
{
public:
	virtual ~ISequenceRecorderExtender() = default;

	virtual TSharedPtr<IDetailsView> MakeSettingDetailsView() = 0;

	DECLARE_DELEGATE_OneParam(FListViewSelectionChanged, USequenceRecordingBase*);
	virtual TSharedPtr<SWidget> MakeListWidget(TSharedPtr<SListView<USequenceRecordingBase*>>& OutCreatedListView, FListViewSelectionChanged OnListViewSelectionChanged) = 0;

	virtual void SetListViewSelection(USequenceRecordingBase* InSelectedBase) = 0;

	virtual USequenceRecordingBase* AddNewQueueRecording(UObject* SequenceRecordingObjectToRecord) = 0;

	virtual void BuildQueuedRecordings(const TArray<USequenceRecordingBase*>& InQueuedRecordings) = 0;
};

