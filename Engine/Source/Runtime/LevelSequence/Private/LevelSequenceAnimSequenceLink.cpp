// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceAnimSequenceLink.h"
#include "Animation/AnimSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelSequenceAnimSequenceLink)


void FLevelSequenceAnimSequenceLinkItem::SetAnimSequence(UAnimSequence* InAnimSequence)
{
	PathToAnimSequence = FSoftObjectPath(InAnimSequence);
}

UAnimSequence* FLevelSequenceAnimSequenceLinkItem::ResolveAnimSequence()
{
	UObject *Object = PathToAnimSequence.TryLoad();
	return Cast<UAnimSequence>(Object);
}


ULevelSequenceAnimSequenceLink::ULevelSequenceAnimSequenceLink(class FObjectInitializer const& ObjectInitializer)
	: Super(ObjectInitializer)
{

}
