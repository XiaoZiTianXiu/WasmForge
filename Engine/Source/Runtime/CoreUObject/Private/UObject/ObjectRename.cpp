// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/ObjectRename.h"

#include "Misc/StringBuilder.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobalsInternal.h"

namespace UE::Object
{
	void RenameLeakedPackage(UPackage* Package)
	{
		FCoreUObjectInternalDelegates::GetOnLeakedPackageRenameDelegate().Broadcast(Package);
		FName NewName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), Package->GetFName());
		TStringBuilder<FName::StringBufferSize> NewNameString;
		NewNameString << NewName;
		UE_LOGF(LogObj, Log, "Renaming leaked package %ls to %ls", *Package->GetName(), *NewNameString);
		Package->Rename(*NewNameString, nullptr, REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
	}
}
