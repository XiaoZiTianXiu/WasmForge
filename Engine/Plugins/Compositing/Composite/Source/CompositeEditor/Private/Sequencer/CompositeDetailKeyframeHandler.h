// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailKeyframeHandler.h"

class ISequencer;

/**
 * Keyframe handler for the Composite editor panel's DetailsView.
 * Delegates to active Sequencer instances obtained from FLevelEditorSequencerIntegration.
 * Stateless — queries live sequencer state on each call so it handles Sequencer open/close automatically.
 */
class FCompositeDetailKeyframeHandler : public IDetailKeyframeHandler
{
public:
	virtual bool IsPropertyKeyable(const UClass* InObjectClass, const IPropertyHandle& PropertyHandle) const override;
	virtual bool IsPropertyKeyingEnabled() const override;
	virtual bool IsPropertyAnimated(const IPropertyHandle& PropertyHandle, UObject* ParentObject) const override;
	virtual void OnKeyPropertyClicked(const IPropertyHandle& KeyedPropertyHandle) override;
	virtual EPropertyKeyedStatus GetPropertyKeyedStatus(const IPropertyHandle& PropertyHandle) const override;

private:
	TArray<TWeakPtr<ISequencer>> GetSequencers() const;
};
