// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithDataprepFetcher.h"

#include "DatasmithContentBlueprintLibrary.h"

#define LOCTEXT_NAMESPACE "DatasmithDataprepFetcher"

/* UDataprepStringMetadataValueFetcher methods
 *****************************************************************************/
TArray<FString> UDatasmithStringMetadataValueFetcher::Fetch_Implementation(const UObject* Object, bool& bOutFetchSucceded) const
{
	if ( Object ) 
	{
		bOutFetchSucceded = true;
		bool bMatchPartialKey = KeyMatch == EMetadataKeyMatchingCriteria::Contains;
		return UDatasmithContentBlueprintLibrary::GetDatasmithUserDataValuesForKey( const_cast< UObject* >( Object ), Key, bMatchPartialKey);
	}

	bOutFetchSucceded = false;
	return {};
}

FText UDatasmithStringMetadataValueFetcher::GetNodeDisplayFetcherName_Implementation() const
{
	return LOCTEXT("NodeDisplayFetcher_MetadataValue", "Metadata");
}

bool UDatasmithStringMetadataValueFetcher::IsThreadSafe() const
{
	return true;
}

#undef LOCTEXT_NAMESPACE
