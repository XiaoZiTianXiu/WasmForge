// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TG_Factory.h"
#include "Model/ModelObject.h"
#include "TextureGraph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Factory)

UTG_Factory::UTG_Factory()
{
    SupportedClass = UTextureGraph::StaticClass();
    bCreateNew = true;
    bEditAfterNew = true;
}

UObject* UTG_Factory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
    UTextureGraph* TextureGraph = NewObject<UTextureGraph>(InParent, Class, Name, Flags, Context);

    check(TextureGraph);

	TextureGraph->Construct(Name.GetPlainNameString());

    return TextureGraph;
}
