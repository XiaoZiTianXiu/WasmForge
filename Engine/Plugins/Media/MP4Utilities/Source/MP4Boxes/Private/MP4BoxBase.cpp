// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MP4BoxBase.h"
#include "MP4Boxes.h"
#include "MP4BoxesModule.h"

namespace MP4Boxes
{

	TArray<uint8> FMP4BoxBase::GetBoxDataRAW() const
	{
		return BoxInfo.GetBoxDataRAW();
	}

	bool FMP4BoxBase::ProcessBoxChildrenRecursively(MP4Utilities::FMP4AtomReader& InOutReader, const MP4Utilities::FMP4BoxInfo& InCurrentBoxInfo, int32 InCurrentTreeDepth)
	{
		// For safeties sake we do not allow a box tree that is deeper than any regular mp4 file should be.
		if (InCurrentTreeDepth > 16)
		{
			UE_LOGF(LogMP4Boxes, Error, "Box tree structure exceeds permitted nesting depth!");
			return false;
		}
		MP4Utilities::FMP4BoxInfo bi;
		while(InOutReader.ParseIntoBoxInfo(bi, InCurrentBoxInfo.Offset + InCurrentBoxInfo.DataOffset + InOutReader.GetCurrentOffset()))
		{
			TSharedPtr<FMP4BoxBase, ESPMode::ThreadSafe> Child = FMP4BoxFactory::Get().Create(AsWeak(), bi);
			if (AddChildBox(Child) && !Child->IsLeafBox() && !Child->IsListOfEntries())
			{
				MP4Utilities::FMP4AtomReader ar(Child->BoxInfo.Data);
				if (!Child->ProcessBoxChildrenRecursively(ar, Child->BoxInfo, InCurrentTreeDepth+1))
				{
					return false;
				}
			}
			InOutReader.SkipBytes(bi.Size - bi.DataOffset);
		}
		return true;
	}


	bool FMP4BoxTreeParser::ParseBoxTreeInternal(const TWeakPtr<FMP4BoxBase, ESPMode::ThreadSafe>& InParent, const MP4Utilities::FMP4BoxInfo& InBox, int32 InCurrentTreeDepth)
	{
		// For safeties sake we do not allow a box tree that is deeper than any regular mp4 file should be.
		if (InCurrentTreeDepth > 16)
		{
			UE_LOGF(LogMP4Boxes, Error, "Box tree structure exceeds permitted nesting depth!");
			return false;
		}
		BoxTree = FMP4BoxFactory::Get().Create(InParent, InBox);
		// Parse the enclosed box recursively unless it contains
		// a list of entries that only the box knows how to parse.
		if (BoxTree.IsValid() && !BoxTree->IsLeafBox() && !BoxTree->IsListOfEntries())
		{
			// The data of this container box represents one or several other boxes.
			// We need to parse them one by one until there is no more data here.
			const TConstArrayView<uint8>& bd(BoxTree->GetBoxData());
			const uint8* BoxData = bd.GetData();
			int64 BoxBytesRemaining = bd.Num();
			int64 NextBoxOffset = BoxTree->GetBoxFileOffset() + BoxTree->GetBoxDataOffset();
			while(BoxBytesRemaining > 0)
			{
				MP4Utilities::FMP4AtomReader bh(MakeConstArrayView(BoxData, BoxBytesRemaining));
				MP4Utilities::FMP4BoxInfo bi;
				if (!bh.ParseIntoBoxInfo(bi, NextBoxOffset))
				{
					return false;
				}
				FMP4BoxTreeParser bp;
				if (!bp.ParseBoxTreeInternal(BoxTree, bi, InCurrentTreeDepth+1))
				{
					return false;
				}
				BoxTree->AddChildBox(MoveTemp(bp.BoxTree));
				BoxData += bi.Size;
				BoxBytesRemaining -= bi.Size;
				NextBoxOffset = bi.Offset + bi.Size;
			}
		}
		return true;
	}

	bool FMP4BoxTreeParser::ParseBoxTree(const TSharedPtr<MP4Utilities::FMP4BoxInfo, ESPMode::ThreadSafe>& InRootBox)
	{
		check(InRootBox.IsValid());
		bool bOk = ParseBoxTreeInternal(nullptr, *InRootBox, 0);
		if (bOk && BoxTree.IsValid())
		{
			BoxTree->SetRootBoxData(InRootBox);
		}
		return bOk;
	}

} // namespace MP4Boxes
