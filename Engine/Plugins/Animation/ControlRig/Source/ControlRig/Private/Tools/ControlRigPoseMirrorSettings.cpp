// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Tools/ControlRigPoseMirrorSettings.h"

#include "Tools/ControlRigPoseMirrorTable.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigPoseMirrorSettings)

UControlRigPoseMirrorSettings::UControlRigPoseMirrorSettings()
{
	MirrorAxis = EAxis::X;
	AxisToFlip = EAxis::X;
	MirrorMatchTolerance = .28;
}

#if WITH_EDITOR
//property changed so reset the cached mirror tables
void UControlRigPoseMirrorSettings::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	FControlRigPoseMirrorTable MirrorTable;
	MirrorTable.Reset();
	SaveConfig();
}
#endif
