// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowSkeletalMeshAttachment.h"
#include "Dataflow/DataflowContent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Engine/SkeletalMesh.h"

void UDataflowSkeletalMeshAttachment::WriteDataflowContent(const TObjectPtr<UDataflowBaseContent>& DataflowContent) const
{
	if (const TObjectPtr<UDataflowSkeletalContent> Content = Cast<UDataflowSkeletalContent>(DataflowContent))
	{
		Content->SetDataflowAsset(GetDataflowInstance().GetDataflowAsset());
		Content->SetDataflowTerminal(GetDataflowInstance().GetDataflowTerminal().ToString());

		if (USkeletalMesh* SkmAsset = GetTypedOuter<USkeletalMesh>())
		{
			Content->SetSkeletalMesh(SkmAsset);
		}
	}
}

void UDataflowSkeletalMeshAttachment::ReadDataflowContent(const TObjectPtr<UDataflowBaseContent>& DataflowContent)
{

}

TObjectPtr<UDataflowBaseContent> UDataflowSkeletalMeshAttachment::CreateDataflowContent()
{
	TObjectPtr<UDataflowBaseContent> BaseContent = NewObject<UDataflowSkeletalContent>();

	BaseContent->SetDataflowOwner(this);
	BaseContent->SetTerminalAsset(this);

	WriteDataflowContent(BaseContent);

	return BaseContent;
}

FString UDataflowSkeletalMeshAttachment::GetPreviewActorPath() const
{
	return TEXT("/Dataflow/BP_SkeletalMeshPreview.BP_SkeletalMeshPreview_C");
}