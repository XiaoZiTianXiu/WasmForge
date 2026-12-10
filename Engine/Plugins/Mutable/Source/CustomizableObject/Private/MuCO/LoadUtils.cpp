// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/LoadUtils.h"

#include "AssetRegistry/AssetData.h"


namespace UE::Mutable::Private
{
	UObject* LoadObject(const FAssetData& DataAsset)
	{
#if	WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
	
		return DataAsset.GetAsset();
	}


	UObject* LoadObject(const FSoftObjectPath& Path)
	{
#if	WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
	
		return Path.TryLoad();
	}
	

	UObject* LoadObject(const FSoftObjectPtr& SoftObject)
	{
#if	WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
	
		return SoftObject.LoadSynchronous();
	}
}
