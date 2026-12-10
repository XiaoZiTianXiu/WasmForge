// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "Widgets/SWindow.h"

class ULoadAnimToControlRigSettings;

DECLARE_DELEGATE_OneParam(FLoadAnimToControlRigDelegate, ULoadAnimToControlRigSettings*);

//dialog to show ULoadAnimToControlRigSettings properties for loading animation into a control rig section
struct  FLoadAnimToControlRigDialog
{
	static void GetLoadAnimParams(FLoadAnimToControlRigDelegate& Delegate, const FOnWindowClosed& OnClosedDelegate);
};