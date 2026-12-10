// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlayerCore.h"

namespace Electra
{
namespace ABR
{
	//! (bool) true to just finish the currently loading segment when rebuffering. false to start over with.
	//const FName OptionKeyABR_RebufferingContinuesLoading(TEXT("abr:rebuffering_continues_loading"));

	//! (int) HTTP status code if returned by CDN for any segment request will take that stream permanently offline.
	const FName OptionKeyABR_CDNSegmentDenyHTTPStatus(TEXT("abr:cdn_deny_httpstatus"));
}
} // namespace Electra


