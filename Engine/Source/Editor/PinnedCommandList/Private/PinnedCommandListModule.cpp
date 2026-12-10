// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPinnedCommandListModule.h"
#include "Modules/ModuleManager.h"
#include "SPinnedCommandList.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class IPinnedCommandList;

class FPinnedCommandListModule : public IPinnedCommandListModule
{
public:
	virtual TSharedRef<IPinnedCommandList> CreatePinnedCommandList(const FName& InContextName) override
	{
		return SNew(SPinnedCommandList, InContextName);
	}
};

IMPLEMENT_MODULE(FPinnedCommandListModule, PinnedCommandList)
