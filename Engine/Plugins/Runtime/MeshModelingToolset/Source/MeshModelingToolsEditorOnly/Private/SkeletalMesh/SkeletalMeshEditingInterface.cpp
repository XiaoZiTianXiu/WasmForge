// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletalMesh/SkeletalMeshEditingInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SkeletalMeshEditingInterface)

TSharedPtr<ISkeletalMeshNotifier> ISkeletalMeshEditingInterface::GetNotifier()
{
	if (!Notifier)
	{
		Notifier = MakeShared<FSkeletalMeshToolNotifier>(TWeakInterfacePtr<ISkeletalMeshEditingInterface>(this));
	}
	
	return Notifier;
}



bool ISkeletalMeshEditingInterface::NeedsNotification() const
{
	return Notifier && Notifier->Delegate().IsBound(); 
}

bool ISkeletalMeshEditingInterface::CanModifySkeleton() const
{
	return false;
}

TSharedPtr<SWidget> ISkeletalMeshEditingInterface::GetCustomSkeletonTreeWidget(TSharedPtr<ISkeletalMeshEditorBinding> EditorBinding)
{
	return nullptr;
}

FSkeletalMeshToolNotifier::FSkeletalMeshToolNotifier(TWeakInterfacePtr<ISkeletalMeshEditingInterface> InInterface)
	: ISkeletalMeshNotifier()
	, Interface(InInterface)
{}

void FSkeletalMeshToolNotifier::HandleNotification(const TArray<FName>& BoneNames, const ESkeletalMeshNotifyType InNotifyType)
{
	if (Interface.IsValid())
	{
		Interface->HandleSkeletalMeshModified(BoneNames, InNotifyType);
	}
}
