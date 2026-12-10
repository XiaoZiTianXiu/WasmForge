// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

namespace UE
{
namespace Sequencer
{

template<typename T>
class TSharedListItem : public TSharedFromThis<T>
{
public:
	virtual ~TSharedListItem()
	{
		Unlink();
	}

	TSharedPtr<T> Next() const
	{
		return NextLink;
	}

	void Link(TSharedPtr<T>& Head)
	{
		if (Head)
		{
			Head->PrevLink = &NextLink;
		}

		NextLink = Head;
		PrevLink = &Head;
		Head = this->AsShared();
	}

	void Unlink()
	{
		if (NextLink)
		{
			NextLink->PrevLink = PrevLink;
		}
		if (PrevLink)
		{
			*PrevLink = NextLink;
		}

		NextLink = nullptr;
		PrevLink = nullptr;
	}

private:

	TSharedPtr<T> NextLink;
	TSharedPtr<T>* PrevLink = nullptr;
};


template<typename T>
class TWeakListItem
{
public:

};

} // namespace Sequencer
} // namespace UE