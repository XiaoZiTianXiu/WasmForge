// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Delegates/Delegate.h"
#include "SequencerCoreFwd.h"
#include "MVVM/Selection/SequencerCoreSelectionTypes.h"
//#include "MVVM/Extensions/IOutlinerExtension.h"


namespace UE::Sequencer
{

class IOutlinerExtension;

class FOutlinerSelection : public TSelectionSetBase<FOutlinerSelection, TWeakViewModelPtr<IOutlinerExtension>>
{
public:

	/**
	 * Filter this selection set based on the specified filter type
	 */
	template<typename FilterType>
	TFilteredViewModelSelectionIterator<TWeakViewModelPtr<IOutlinerExtension>, FilterType> Filter() const
	{
		return TFilteredViewModelSelectionIterator<TWeakViewModelPtr<IOutlinerExtension>, FilterType>{ &GetSelected() };
	}

private:

	friend TSelectionSetBase<FOutlinerSelection, TWeakViewModelPtr<IOutlinerExtension>>;

	SEQUENCERCORE_API bool OnSelectItem(const TWeakViewModelPtr<IOutlinerExtension>& WeakViewModel);
	SEQUENCERCORE_API void OnDeselectItem(const TWeakViewModelPtr<IOutlinerExtension>& WeakViewModel);
};


} // namespace UE::Sequencer