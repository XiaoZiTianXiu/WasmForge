// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowAttachment.h"
#include "PhysicsEngine/PhysicsAsset.h"

UDataflowAttachment::UDataflowAttachment()
	: Instance(this)
{}

const FDataflowInstance& UDataflowAttachment::GetDataflowInstance() const
{
	return Instance;
}

FDataflowInstance& UDataflowAttachment::GetDataflowInstance()
{
	return Instance;
}

void UDataflowAttachment::PostLoad()
{
	Super::PostLoad();
	Instance.PostLoad();
}

// Provides trhe path to the preview actor to be used in the corresponding Dataflow editor
FString UDataflowAttachment::GetPreviewActorPath() const
{
	return FString();
}


//==============================================================================================

/*static*/ FDataflowAttachmentFactory& FDataflowAttachmentFactory::Get()
{
	static FDataflowAttachmentFactory Instance;
	return Instance;
}

void FDataflowAttachmentFactory::Register(FName ClassName, FCreateAttachmentFunction CreateFunction)
{
	CreateFunctionsByName.Add(ClassName, CreateFunction);
}

UDataflowAttachment* FDataflowAttachmentFactory::FDataflowAttachmentFactory::Create(UObject* Owner)
{
	const FName OwnerClassName = Owner->GetClass()->GetFName();
	if (FCreateAttachmentFunction* Function = CreateFunctionsByName.Find(OwnerClassName))
	{
		if (Function->IsSet())
		{
			return (*Function)(Owner);
		}
	}
	return nullptr;
}

bool FDataflowAttachmentFactory::CanCreate(const UClass* OwnerClass) const
{
	const FCreateAttachmentFunction* Function = OwnerClass ? CreateFunctionsByName.Find(OwnerClass->GetFName()) : nullptr;
	return Function && Function->IsSet();
}

