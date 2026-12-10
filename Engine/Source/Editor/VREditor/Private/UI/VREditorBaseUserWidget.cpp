// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/VREditorBaseUserWidget.h"
#include "UI/VREditorFloatingUI.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VREditorBaseUserWidget)

PRAGMA_DISABLE_DEPRECATION_WARNINGS


UVREditorBaseUserWidget::UVREditorBaseUserWidget( const FObjectInitializer& ObjectInitializer )
	: Super( ObjectInitializer ),
	  Owner( nullptr )
{
}


void UVREditorBaseUserWidget::SetOwner( class AVREditorFloatingUI* NewOwner )
{
	Owner = NewOwner;
}


PRAGMA_ENABLE_DEPRECATION_WARNINGS
