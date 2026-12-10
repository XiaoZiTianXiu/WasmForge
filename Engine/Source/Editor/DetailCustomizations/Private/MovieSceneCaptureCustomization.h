// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Delegates/IDelegateInstance.h"
#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplates.h"

class IDetailLayoutBuilder;
class IPropertyUtilities;
class UObject;
struct FPropertyChangedEvent;

class FMovieSceneCaptureCustomization : public IDetailCustomization
{
public:
	FMovieSceneCaptureCustomization();
	~FMovieSceneCaptureCustomization();

	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	
private:

	void OnObjectPostEditChange( UObject* Object, FPropertyChangedEvent& PropertyChangedEvent );
	void OnObjectsReplaced(const TMap<UObject*, UObject*>& OldToNewInstanceMap);

	TArray<TWeakObjectPtr<>> ObjectsBeingCustomized;
	TSharedPtr<IPropertyUtilities> PropertyUtilities;

	FDelegateHandle PropertyChangedHandle;
	FDelegateHandle ObjectsReplacedHandle;
};
