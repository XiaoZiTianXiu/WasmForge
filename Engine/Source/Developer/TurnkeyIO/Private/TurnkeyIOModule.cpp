// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITurnkeyIOModule.h"
#include "TurnkeyEditorIOServer.h"

class FTurnkeyIOModule : public ITurnkeyIOModule
{
public:
	virtual void StartupModule() override
	{
#if WITH_TURNKEY_EDITOR_IO_SERVER
		TurnkeyEditorIOServer = MakeShared<FTurnkeyEditorIOServer>();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_TURNKEY_EDITOR_IO_SERVER
		TurnkeyEditorIOServer.Reset();
#endif
	}


	virtual FString GetUATParams() const override
	{
		FString Result = TEXT("-EditorIO ");

#if WITH_TURNKEY_EDITOR_IO_SERVER
		if (TurnkeyEditorIOServer.IsValid())
		{
			Result += TurnkeyEditorIOServer->GetUATParams();
		}
#endif

		return Result;
	}

private:

#if WITH_TURNKEY_EDITOR_IO_SERVER
	TSharedPtr<FTurnkeyEditorIOServer> TurnkeyEditorIOServer;
#endif

};


IMPLEMENT_MODULE(FTurnkeyIOModule, TurnkeyIO);

