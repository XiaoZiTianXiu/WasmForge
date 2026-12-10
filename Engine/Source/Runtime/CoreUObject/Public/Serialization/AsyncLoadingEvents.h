// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class FName;
class UObject;
enum class ETypeConstructPhase : uint8;
namespace Verse { struct VPackage; }

// used by the EDL at boot time to coordinate loading with what is going on with the deferred registration stuff
enum class ENotifyRegistrationType
{
	NRT_Class,
	NRT_ClassCDO,
	NRT_Struct,
	NRT_Enum,
	NRT_Package,
	NRT_NoExportObject,
};

enum class ENotifyRegistrationPhase
{
	NRP_Added,
	NRP_Started,
	NRP_Finished,
};

COREUOBJECT_API void NotifyRegistrationEvent(FName PackageName, FName Name, ENotifyRegistrationType NotifyRegistrationType, ENotifyRegistrationPhase NotifyRegistrationPhase, UObject *(*InRegister)(ETypeConstructPhase) = nullptr, bool InbDynamic = false, UObject* FinishedObject = nullptr);
void NotifyScriptVersePackage(Verse::VPackage* Package);
COREUOBJECT_API void NotifyRegistrationComplete();
