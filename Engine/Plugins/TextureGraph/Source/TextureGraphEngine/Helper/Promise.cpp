// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Promise.h"

auto PromiseUtil::OnThread(ENamedThreads::Type ThreadType)
{
	return cti::make_continuable<void>([ThreadType](auto&& Promise)
	{
		AsyncTask(ThreadType, [&Promise]()
		{
			//promise.set_empty();
		});
	});
}