// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TG_InstanceFactory.h"
#include "Model/ModelObject.h"
#include "TextureGraph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_InstanceFactory)

UTG_InstanceFactory::UTG_InstanceFactory()
{
	SupportedClass = UTextureGraphInstance::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UTG_InstanceFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UTextureGraphInstance* TextureGraphInstance = NewObject<UTextureGraphInstance>(InParent, Class, Name, Flags, Context);

	check(TextureGraphInstance);
	TextureGraphInstance->Construct(Name.GetPlainNameString());
	TextureGraphInstance->SetParent(InitialParent);
	return TextureGraphInstance;
}
