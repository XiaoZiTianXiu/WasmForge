// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDisplayAgentVirtualSubject.h"




void UNDisplayAgentVirtualSubject::Update()
{
	UpdateTranslatorsForThisFrame();
}

void UNDisplayAgentVirtualSubject::UpdateFrameData(FLiveLinkFrameDataStruct&& NewFrameData)
{
	UpdateFrameDataSnapshot(MoveTemp(NewFrameData));
}

void UNDisplayAgentVirtualSubject::SetTrackedSubjectInfo(const FLiveLinkSubjectKey& InSubjectKey, TSubclassOf<ULiveLinkRole> InRole)
{
	AssociatedSubject = InSubjectKey;
	Role = InRole;
}

void UNDisplayAgentVirtualSubject::UpdateTranslators(const TArray<ULiveLinkFrameTranslator*>& SourceTranslators)
{
	for (const ULiveLinkFrameTranslator* SourceTranslator : SourceTranslators)
	{
		ULiveLinkFrameTranslator* NewTranslator = DuplicateObject(SourceTranslator, this);
		FrameTranslators.Add(NewTranslator);
	}
}
