// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Builtin/PropertySelector/PropertySelectorFilter.h"

EFilterResult::Type UPropertySelectorFilter::IsActorValid(const FIsActorValidParams& Params) const
{
	return DefaultResult;
}

EFilterResult::Type UPropertySelectorFilter::IsDeletedActorValid(const FIsDeletedActorValidParams& Params) const
{
	return DefaultResult;
}

EFilterResult::Type UPropertySelectorFilter::IsAddedActorValid(const FIsAddedActorValidParams& Params) const
{
	return DefaultResult;
}
