// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "WorldPartition/ContentBundle/ContentBundleTypeFactory.h"

#include "WorldPartition/ContentBundle/ContentBundleClient.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ContentBundleTypeFactory)

TSharedPtr<FContentBundleClient> UContentBundleTypeFactory::CreateClient(const UContentBundleDescriptor* Descriptor, const FString& ClientDisplayName)
{
	return MakeShared<FContentBundleClient>(Descriptor, ClientDisplayName);
}
