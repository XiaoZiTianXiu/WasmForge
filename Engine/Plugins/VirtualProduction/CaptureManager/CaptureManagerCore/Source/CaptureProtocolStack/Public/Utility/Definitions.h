// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"

#define CPS_VERSION 1

namespace UE::CaptureManager
{

DECLARE_LOG_CATEGORY_EXTERN(LogCPSControlMessenger, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogCPSControlCommunication, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogCPSDiscoveryMessenger, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogCPSDiscoveryCommunication, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogCPSExportHandler, Log, All);

}