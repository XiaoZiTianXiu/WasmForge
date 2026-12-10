// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "dna/Reader.h"

namespace dna {

HeaderReader::~HeaderReader() = default;
DescriptorReader::~DescriptorReader() = default;
DefinitionReader::~DefinitionReader() = default;
BehaviorReader::~BehaviorReader() = default;
GeometryReader::~GeometryReader() = default;
MachineLearnedBehaviorReader::~MachineLearnedBehaviorReader() = default;
RBFBehaviorReader::~RBFBehaviorReader() = default;
TwistSwingBehaviorReader::~TwistSwingBehaviorReader() = default;
JointBehaviorMetadataReader::~JointBehaviorMetadataReader() = default;
MachineLearnedBehaviorExtReader::~MachineLearnedBehaviorExtReader() = default;
Reader::~Reader() = default;

}  // namespace dna
