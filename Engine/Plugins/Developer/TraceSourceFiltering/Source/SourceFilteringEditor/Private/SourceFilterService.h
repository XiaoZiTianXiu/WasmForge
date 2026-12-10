// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class ISessionSourceFilterService;

namespace TraceServices
{
	class IAnalysisSession;
}

class FSourceFilterService
{
public:
	/** Retrieves the ISessionSourceFilterService for the provided Trace Session Handle */
	static TSharedRef<ISessionSourceFilterService> GetFilterServiceForSession(uint32 InHandle, TSharedRef<const TraceServices::IAnalysisSession> AnalysisSession);
};
