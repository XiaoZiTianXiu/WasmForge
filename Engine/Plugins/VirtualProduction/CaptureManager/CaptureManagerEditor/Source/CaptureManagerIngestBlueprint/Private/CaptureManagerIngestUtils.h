// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

namespace UE::CaptureManager::Ingest::Private
{

/**
 * When set, UCaptureManagerIngestAsyncResult calls this instead of UCaptureManagerIngestBlueprintLibrary::CancelIngest
 * to cancel an ingest. For tests, which put back the previous value when done.
 */
TFunction<bool(int32)>& GetCancelIngestOverride();

}
