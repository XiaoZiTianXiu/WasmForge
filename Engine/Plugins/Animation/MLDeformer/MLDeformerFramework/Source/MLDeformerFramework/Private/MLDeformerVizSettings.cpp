// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerVizSettings.h"
#include "Animation/AnimSequence.h"

#if WITH_EDITORONLY_DATA
void UMLDeformerVizSettings::SetTestAnimSequence(UAnimSequence* InAnim)
{
	TestAnimSequence = InAnim;
}

const UAnimSequence* UMLDeformerVizSettings::GetTestAnimSequence() const
{
	return TestAnimSequence.LoadSynchronous();
}

UAnimSequence* UMLDeformerVizSettings::GetTestAnimSequence()
{
	return TestAnimSequence.LoadSynchronous();
}
#endif

