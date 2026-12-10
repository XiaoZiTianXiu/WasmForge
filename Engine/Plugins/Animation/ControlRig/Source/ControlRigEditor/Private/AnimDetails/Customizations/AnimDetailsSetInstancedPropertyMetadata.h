// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IPropertyHandle;
class UAnimDetailsProxyBase;

namespace UE::ControlRigEditor::AnimDetailsMetaDataUtil
{
	/** Sets property meta data for the property instance from the data in the template proxy, for example min and max values. */
	void SetInstancedPropertyMetaData(const UAnimDetailsProxyBase& TemplateProxy, const TSharedRef<IPropertyHandle>& ValuePropertyHandle);
}
