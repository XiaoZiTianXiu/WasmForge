// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Core/NetHandle/NetHandle.h"
#include "Containers/UnrealString.h"
#include "Misc/StringBuilder.h"

namespace UE::Net
{

FString FNetHandle::ToString() const
{
	TStringBuilder<64> StringBuilder;
	StringBuilder << *this;
	return FString(StringBuilder.ToView());
}

}

FAnsiStringBuilderBase& operator<<(FAnsiStringBuilderBase& Builder, const UE::Net::FNetHandle& NetHandle)
{
	return Builder.Appendf("NetHandle (Id=%u)", NetHandle.GetId());
}

FUtf8StringBuilderBase& operator<<(FUtf8StringBuilderBase& Builder, const UE::Net::FNetHandle& NetHandle)
{
	return Builder.Appendf(UTF8TEXT("NetHandle (Id=%u)"), NetHandle.GetId());
}

FWideStringBuilderBase& operator<<(FWideStringBuilderBase& Builder, const UE::Net::FNetHandle& NetHandle)
{
	return Builder.Appendf(WIDETEXT("NetHandle (Id=%u)"), NetHandle.GetId());
}
