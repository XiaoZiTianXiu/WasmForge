// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanScriptEditPolicy.h"

#if WITH_EDITOR

#include "MetaHumanCollection.h"
#include "MetaHumanInstance.h"

#include "Kismet/KismetSystemLibrary.h"

namespace UE::MetaHuman::Private
{
	bool CanScriptDirectlyEdit(const UObject* Target, const TCHAR* Operation, const TCHAR* Alternative)
	{
		if (!GIsEditor || !Target)
		{
			return true;
		}

		// A committed Collection's default Instance isn't an asset itself, so an Instance owned
		// by a Collection always takes its Collection's result.
		const UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(Target);
		if (!Collection)
		{
			Collection = Target->GetTypedOuter<UMetaHumanCollection>();
		}

		const UMetaHumanInstance* Instance = Cast<UMetaHumanInstance>(Target);
		if (!Instance)
		{
			Instance = Target->GetTypedOuter<UMetaHumanInstance>();
		}

		const UObject* Owner = nullptr;
		bool bIsSessionStagingCopy = false;
		if (Collection)
		{
			Owner = Collection;
			bIsSessionStagingCopy = Collection->IsSessionStagingCopy();
		}
		else if (Instance)
		{
			Owner = Instance;
			bIsSessionStagingCopy = Instance->IsSessionStagingCopy();
		}

		if (!Owner)
		{
			return true;
		}

		FString Message;
		if (bIsSessionStagingCopy)
		{
			Message = FString::Printf(
				TEXT("%s: '%s' is an editing session's staged copy, which scripts edit only through a session handle. %s"),
				Operation,
				*Owner->GetPathName(),
				Alternative);
		}
		else if (Owner->IsAsset())
		{
			Message = FString::Printf(
				TEXT("%s: '%s' is an asset, which scripts edit only through an editing session. %s"),
				Operation,
				*Owner->GetPathName(),
				Alternative);
		}
		else
		{
			return true;
		}

		UKismetSystemLibrary::RaiseScriptError(Message);
		return false;
	}
}

#endif // WITH_EDITOR
