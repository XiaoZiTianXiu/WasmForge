// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FDatasmithReferenceMaterialSelector;

class DATASMITHTRANSLATOR_API FDatasmithReferenceMaterialManager
{
public:
	FDatasmithReferenceMaterialManager() = default;
	~FDatasmithReferenceMaterialManager();

	static void Create();
	static void Destroy();
	static FDatasmithReferenceMaterialManager& Get();

	FString GetHostFromString( const FString& HostString );

	void RegisterSelector( const TCHAR* Host, TSharedPtr< FDatasmithReferenceMaterialSelector > Selector );
	void UnregisterSelector( const TCHAR* Host );

	const TSharedPtr< FDatasmithReferenceMaterialSelector > GetSelector( const TCHAR* Host ) const;

private:
	static TUniquePtr< FDatasmithReferenceMaterialManager > Instance;

	TMap< FString, TSharedPtr< FDatasmithReferenceMaterialSelector > > Selectors;
};