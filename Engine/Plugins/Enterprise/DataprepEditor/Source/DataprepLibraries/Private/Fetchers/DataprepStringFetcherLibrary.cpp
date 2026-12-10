// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Fetchers/DataprepStringFetcherLibrary.h"

#include "GameFramework/Actor.h"

#define LOCTEXT_NAMESPACE "DataprepStringFetcherLibrary"

/* UDataprepStringObjectNameFetcher methods
 *****************************************************************************/
FString UDataprepStringObjectNameFetcher::Fetch_Implementation(const UObject* Object, bool& bOutFetchSucceded) const
{
	if ( Object )
	{
		bOutFetchSucceded = true;
		return Object->GetName();
	}

	bOutFetchSucceded = false;
	return {};
}

bool UDataprepStringObjectNameFetcher::IsThreadSafe() const 
{
	return true;
}

FText UDataprepStringObjectNameFetcher::GetNodeDisplayFetcherName_Implementation() const
{
	return LOCTEXT("ObjectNameFilterTitle", "Object Name");
}

/* UDataprepStringActorLabelFetcher methods
 *****************************************************************************/
FString UDataprepStringActorLabelFetcher::Fetch_Implementation(const UObject* Object, bool& bOutFetchSucceded) const
{
	if ( const AActor* Actor = Cast<const AActor>( Object ) )
	{
		bOutFetchSucceded = true;
		return Actor->GetActorLabel();
	}

	bOutFetchSucceded = false;
	return {};
}

bool UDataprepStringActorLabelFetcher::IsThreadSafe() const
{
	return true;
}

FText UDataprepStringActorLabelFetcher::GetNodeDisplayFetcherName_Implementation() const
{
	return LOCTEXT("ActorLabelFilterTitle", "Actor Label");
}

#undef LOCTEXT_NAMESPACE
