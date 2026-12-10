// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkXROpenXRExtModule.h"
#include "LiveLinkXROpenXRExt.h"


DEFINE_LOG_CATEGORY(LogLiveLinkXROpenXRExt);


IMPLEMENT_MODULE(FLiveLinkXROpenXRExtModule, LiveLinkXROpenXRExt);


void FLiveLinkXROpenXRExtModule::StartupModule()
{
	OpenXrExt = MakeShared<FLiveLinkXROpenXRExtension>();
}


void FLiveLinkXROpenXRExtModule::ShutdownModule()
{
	OpenXrExt.Reset();
}


TSharedPtr<FLiveLinkXROpenXRExtension> FLiveLinkXROpenXRExtModule::GetExtension()
{
	return OpenXrExt;
}
