// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma  once

#include "TraceServices/Model/AnalysisSession.h"
#include "Templates/Function.h"

namespace TraceServices
{
	struct FStringDefinition
	{
		/**
		 * Display string. The pointer is valid during the analysis session.
		 */
		const TCHAR* Display;

		static FString ToString(const void* Data)
		{
			const FStringDefinition* Def = (const FStringDefinition*) Data;
			return FString(Def->Display);
		}
	};
}