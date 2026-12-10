// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanInstanceParameterCollection.h"

FMetaHumanInstanceParameterCollectionEditor FMetaHumanInstanceParameterCollection::Edit()
{
	return FMetaHumanInstanceParameterCollectionEditor(SortedElements);
}

FMetaHumanInstanceParameterCollectionView FMetaHumanInstanceParameterCollection::View() const
{
	return FMetaHumanInstanceParameterCollectionView(MakeConstArrayView(SortedElements));
}

void FMetaHumanInstanceParameterCollection::PostSerialize(const FArchive& Ar)
{
	Edit().PostSerialize(Ar);
}
