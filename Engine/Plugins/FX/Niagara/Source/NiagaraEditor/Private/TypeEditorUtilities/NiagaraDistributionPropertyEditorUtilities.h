// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "INiagaraEditorTypeUtilities.h"

struct FNiagaraClipboardPortableValue;
class IPropertyHandle;

class FNiagaraDistributionPropertyEditorUtilities : public FNiagaraEditorPropertyUtilities
{
public:
	virtual bool SupportsClipboardPortableValues() const override;
	virtual bool TryUpdateClipboardPortableValueFromProperty(const IPropertyHandle& InPropertyHandle, FNiagaraClipboardPortableValue& InTargetClipboardPortableValue) const override;
	virtual bool TryUpdatePropertyFromClipboardPortableValue(const FNiagaraClipboardPortableValue& InSourceClipboardPortableValue, IPropertyHandle& InPropertyHandle) const override;
};