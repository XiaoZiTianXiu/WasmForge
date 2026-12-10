// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UbaStringBuffer.h"
#include "UbaVector.h"

namespace uba
{
	struct SessionInfoField { TString name, value; };
	// Adapter for today's agent descriptions. Unknown fragments remain Details.
	void ParseSessionInfo(StringView text, Vector<SessionInfoField>& fields);
}
