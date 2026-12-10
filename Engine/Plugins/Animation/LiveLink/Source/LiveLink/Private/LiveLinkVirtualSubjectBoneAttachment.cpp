// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkVirtualSubjectBoneAttachment.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveLinkVirtualSubjectBoneAttachment)

#define LOCTEXT_NAMESPACE "VirtualSubjectBoneAttachment"

bool FLiveLinkVirtualSubjectBoneAttachment::IsValid(const TArray<FLiveLinkSubjectName>& ActiveSubjects) const
{
	if (ParentSubject.IsNone() || ChildSubject.IsNone())
	{
		LastError = LOCTEXT("InvalidSubjectError", "One or more subject name is not specified.");
	}
	else if (ParentBone.IsNone() || ChildBone.IsNone())
	{
		LastError = LOCTEXT("InvalidBoneError", "One or more bone name is not specified.");
	}
	else if (!ActiveSubjects.Contains(ParentSubject) || !ActiveSubjects.Contains(ChildSubject))
	{
		LastError = LOCTEXT("DisabledSubject", "One or more subject is not enabled.");
	}
	else
	{
		LastError = FText::GetEmpty();
		return true;
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
