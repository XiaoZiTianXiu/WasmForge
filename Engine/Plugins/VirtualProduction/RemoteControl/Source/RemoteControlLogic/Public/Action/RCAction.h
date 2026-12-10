// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RCAction.generated.h"

class URCBehaviour;
class URemoteControlPreset;

/**
 * Base class for remote control action 
 */
UCLASS()
class REMOTECONTROLLOGIC_API URCAction : public UObject
{
	GENERATED_BODY()

public:
	/** Execute action */
	virtual void Execute() const {}

	FName GetExposedFieldLabel() const;

	virtual void CopyTo(URCAction* Action) {}

	/** Returns the parent Behaviour associated with this Action */
	URCBehaviour* GetParentBehaviour() const;

	/** Invoked when this Action item value change */
	void NotifyActionValueChanged();

	/**
	 * @brief Called internally when entity Ids are renewed.
	 * @param InEntityIdMap Map of old Id to new Id.
	 */
	virtual void UpdateEntityIds(const TMap<FGuid, FGuid>& InEntityIdMap);

	virtual void UpdateEntityUsage(const URCBehaviour* InBehavior, TMap<FGuid, TSet<UObject*>>& InEntityToBehavior) const;

public:
	/** Exposed Property or Function field Id*/
	UPROPERTY()
	FGuid ExposedFieldId;

	/** Action Id */
	UPROPERTY()
	FGuid Id;

	/** Reference to preset */
	UPROPERTY()
	TWeakObjectPtr<URemoteControlPreset> PresetWeakPtr;
};