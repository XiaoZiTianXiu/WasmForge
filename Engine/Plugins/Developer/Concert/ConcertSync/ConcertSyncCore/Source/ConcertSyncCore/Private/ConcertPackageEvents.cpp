// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertPackageEvents.h"

namespace UE::ConcertSyncCore::ConcertPackageEvents
{
	FConcertBeginSendPackageDelegate& OnLocalBeginSendPackage()
	{
		static FConcertBeginSendPackageDelegate Instance;
		return Instance;
	}
	
	FConcertFinishSendPackageDelegate& OnLocalFinishSendPackage()
	{
		static FConcertFinishSendPackageDelegate Instance;
		return Instance;
	}

	FConcertBeginSendPackageDelegate& OnRemoteBeginSendPackage()
	{
		static FConcertBeginSendPackageDelegate Instance;
		return Instance;
	}

	FConcertFinishSendPackageDelegate& OnRemoteFinishSendPackage()
	{
		static FConcertFinishSendPackageDelegate Instance;
		return Instance;
	}

	FConcertRejectSendPackageDelegate& OnRejectRemoteSendPackage()
	{
		static FConcertRejectSendPackageDelegate Instance;
		return Instance;
	}
}