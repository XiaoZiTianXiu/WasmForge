// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVR/DMXMVRVersion.h"


const FString FDMXMVRVersion::GetMajorVersionAsString() 
{ 
	return FString::FromInt(FDMXMVRVersion::MajorVersion); 
}

const FString FDMXMVRVersion::GetMinorVersionAsString() 
{ 
	return FString::FromInt(FDMXMVRVersion::MinorVersion); 
}
