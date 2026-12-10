// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/TitleFileCommon.h"

#include "OnlineSubsystemTypes.h"

using IOnlineTitleFilePtr = TSharedPtr<class IOnlineTitleFile>;

namespace UE::Online {

class FTitleFileOSSAdapter : public FTitleFileCommon
{
public:
	using Super = FTitleFileCommon;

	using FTitleFileCommon::FTitleFileCommon;

	// IOnlineComponent
	virtual void PostInitialize() override;

	// ITitleFile
	virtual TOnlineAsyncOpHandle<FTitleFileEnumerateFiles> EnumerateFiles(FTitleFileEnumerateFiles::Params&& Params) override;
	virtual TOnlineResult<FTitleFileGetEnumeratedFiles> GetEnumeratedFiles(FTitleFileGetEnumeratedFiles::Params&& Params) override;
	virtual TOnlineAsyncOpHandle<FTitleFileReadFile> ReadFile(FTitleFileReadFile::Params&& Params) override;

protected:
	IOnlineTitleFilePtr TitleFileInterface = nullptr;

	TOptional<TArray<FString>> EnumeratedFiles;
};

/* UE::Online */ }
