// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigComponentDetails.h"
#include "UObject/Class.h"
#include "ControlRigComponent.h"

#define LOCTEXT_NAMESPACE "ControlRigComponentDetails"

TSharedRef<IDetailCustomization> FControlRigComponentDetails::MakeInstance()
{
	return MakeShareable( new FControlRigComponentDetails );
}

void FControlRigComponentDetails::CustomizeDetails( IDetailLayoutBuilder& DetailBuilder )
{
}

#undef LOCTEXT_NAMESPACE
