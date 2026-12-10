// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertReplicationScriptingModule.h"

#include "Modules/ModuleManager.h"

namespace UE::ConcertReplicationScripting
{
	void FConcertReplicationScriptingModule::StartupModule()
	{}

	void FConcertReplicationScriptingModule::ShutdownModule()
	{}
}

IMPLEMENT_MODULE(UE::ConcertReplicationScripting::FConcertReplicationScriptingModule, ConcertReplicationScripting);