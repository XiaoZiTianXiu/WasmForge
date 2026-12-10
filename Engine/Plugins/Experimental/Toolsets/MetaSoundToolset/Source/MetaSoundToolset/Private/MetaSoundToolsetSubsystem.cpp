// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaSoundToolsetSubsystem.h"

#include "Editor.h"
#include "MetasoundBuilderBase.h"

UMetaSoundToolsetSubsystem* UMetaSoundToolsetSubsystem::Get()
{
	return GEditor ? GEditor->GetEditorSubsystem<UMetaSoundToolsetSubsystem>() : nullptr;
}

void UMetaSoundToolsetSubsystem::RegisterAttachment(FName BuilderName, const FString& AssetPath,
	UObject* Asset, UMetaSoundBuilderBase* Builder)
{
	FMetaSoundToolsetAttachment Attachment;
	Attachment.AssetPath = AssetPath;
	Attachment.Asset = Asset;
	Attachment.Builder = Builder;
	Attachments.Add(BuilderName, MoveTemp(Attachment));
}

const FMetaSoundToolsetAttachment* UMetaSoundToolsetSubsystem::FindAttachment(FName BuilderName) const
{
	return Attachments.Find(BuilderName);
}

void UMetaSoundToolsetSubsystem::DropAttachment(FName BuilderName)
{
	Attachments.Remove(BuilderName);
}

void UMetaSoundToolsetSubsystem::MarkDirty(FName BuilderName)
{
	if (const FMetaSoundToolsetAttachment* Attachment = Attachments.Find(BuilderName))
	{
		if (Attachment->Asset)
		{
			Attachment->Asset->Modify();
		}
	}
}
