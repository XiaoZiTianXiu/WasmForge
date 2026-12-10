// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HttpManager.h"

class FHttpThread;

class FAppleHttpManager : public FHttpManager
{
	//~ Begin HttpManager Interface
protected:
	virtual FHttpThreadBase* CreateHttpThread() override;
	//~ End HttpManager Interface
};
