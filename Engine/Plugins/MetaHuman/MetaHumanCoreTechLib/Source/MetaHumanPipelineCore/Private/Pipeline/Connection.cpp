// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Pipeline/Connection.h"

namespace UE::MetaHuman::Pipeline
{

FConnection::FConnection(const TSharedPtr<FNode>& InFrom, const TSharedPtr<FNode>& InTo, int32 InFromGroup, int32 InToGroup)
	: From(InFrom), To(InTo), FromGroup(InFromGroup), ToGroup(InToGroup)
{
}

}
