// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Metadata/PCGMetadataAttributeTraits.h"

#include "Utils/PCGLogErrors.h"

void PCG::Private::LogNotLoadedObjectNotOnGameThread(const FSoftObjectPath& InObjectPath)
{
#if !NO_LOGGING
	PCGLog::LogErrorOnGraph(FText::Format(
		NSLOCTEXT("PCGMetadataAttributeTraits", "NotGameThread", "Tried to write '{0}' into an Object property, but it wasn't loaded and it is not on the game thread. We can't load objects outside of the game thread."),
		FText::FromString(InObjectPath.ToString())));
#endif // !NO_LOGGING
}
