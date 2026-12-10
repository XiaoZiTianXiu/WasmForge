// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlayerCore.h"

namespace Electra
{

struct FABRDownloadProgressDecision
{
	FABRDownloadProgressDecision()
		: Flags(EDecisionFlags::eABR_Continue)
	{
	}
	void Reset()
	{
		Flags = EDecisionFlags::eABR_Continue;
		Reason.Empty();
	}
	enum EDecisionFlags
	{
		eABR_Continue			= 0,
		eABR_AbortDownload		= 1 << 0,
		eABR_EmitPartialData	= 1 << 1,
		eABR_InsertFillerData	= 1 << 2,
	};
	EDecisionFlags		Flags;
	FString				Reason;
};

} // namespace Electra


