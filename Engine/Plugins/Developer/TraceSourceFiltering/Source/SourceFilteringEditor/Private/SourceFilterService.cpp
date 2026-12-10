// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceFilterService.h"



#if WITH_EDITOR
#include "EditorSessionSourceFilterService.h"
#endif

TSharedRef<ISessionSourceFilterService> FSourceFilterService::GetFilterServiceForSession(uint32 InHandle, TSharedRef<const TraceServices::IAnalysisSession> AnalysisSession)
{
	TSharedPtr<ISessionSourceFilterService> NewService = nullptr;		
	NewService = MakeShareable(new FEditorSessionSourceFilterService());
	return NewService->AsShared();
}
