// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserInitializer.h"

#include "AnimNode_ChooserPlayer.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChooserInitializer)

#define LOCTEXT_NAMESPACE "ChooserInitializer"


void FGenericChooserInitializer::InitializeSignature(UChooserSignature* Chooser) const
{
	Chooser->ContextData = ContextData;
	Chooser->ResultType = ResultType;
	Chooser->OutputObjectType = OutputObjectType;
}

void FChooserPlayerInitializer::InitializeSignature(UChooserSignature* Chooser) const
{
	Chooser->ContextData.SetNum(2);
	Chooser->ContextData[0].InitializeAs(FContextObjectTypeClass::StaticStruct());
	FContextObjectTypeClass& ClassData = Chooser->ContextData[0].GetMutable<FContextObjectTypeClass>();
	if (AnimClass)
	{
		ClassData.Class = AnimClass;		
	}
	else
	{
		ClassData.Class = UAnimInstance::StaticClass();
	}
	ClassData.Direction = EContextObjectDirection::ReadWrite;
	
	Chooser->ContextData[1].InitializeAs(FContextObjectTypeStruct::StaticStruct());
	FContextObjectTypeStruct& StructData = Chooser->ContextData[1].GetMutable<FContextObjectTypeStruct>();
	StructData.Struct = FChooserPlayerSettings::StaticStruct();
	StructData.Direction = EContextObjectDirection::Write;
	
	Chooser->OutputObjectType = UAnimationAsset::StaticClass();
}

void FNoPrimaryResultChooserInitializer::InitializeSignature(UChooserSignature* Chooser) const
{
	Chooser->ContextData = ContextData;
	Chooser->ResultType = EObjectChooserResultType::NoPrimaryResult;

	// Dummy result type
	Chooser->OutputObjectType = UClass::StaticClass();
}


#undef LOCTEXT_NAMESPACE
