// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OXRVisionOSAppDelegate.h"
#include "IOS/IOSAppDelegate.h"

CP_OBJECT_cp_layer_renderer* OXRVisionOS::GetSwiftLayerRenderer()
{
	return [IOSAppDelegate GetDelegate].SwiftLayer;
}

int OXRVisionOS::GetSwiftNumViewports()
{
	return  [IOSAppDelegate GetDelegate].SwiftLayerViewports.count;
}
CGRect OXRVisionOS::GetSwiftViewportRect(int Index)
{
	return  [[[IOSAppDelegate GetDelegate].SwiftLayerViewports objectAtIndex:Index] CGRectValue];
}

