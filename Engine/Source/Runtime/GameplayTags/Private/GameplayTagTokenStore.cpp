// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayTagTokenStore.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"

namespace UE::Net
{

 FGameplayTagTokenStore::FGameplayTagTokenStore(FNetTokenStore& TokenStore) : FNameTokenStore(TokenStore)
 {
 }

FNetToken FGameplayTagTokenStore::GetOrCreateToken(FGameplayTag Tag)
{ 
	return FNameTokenStore::GetOrCreateToken(Tag.GetTagName());
}

FGameplayTag FGameplayTagTokenStore::ResolveToken(FNetToken Token, const FNetTokenStoreState* RemoteTokenStoreState) const
{
	const FName TagName = FNameTokenStore::ResolveToken(Token, RemoteTokenStoreState);
	return TagName.IsNone() ? FGameplayTag() : UGameplayTagsManager::Get().RequestGameplayTag(TagName);
}

}
