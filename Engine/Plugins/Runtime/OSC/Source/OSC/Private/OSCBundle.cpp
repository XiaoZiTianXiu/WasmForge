// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "OSCBundle.h"

#include "OSCBundlePacket.h"


FOSCBundle::FOSCBundle()
	: Packet(MakeShared<UE::OSC::FBundlePacket>())
{
}

FOSCBundle::FOSCBundle(const TSharedPtr<UE::OSC::IPacket>& InPacket)
	: Packet(InPacket.Get())
{
}

FOSCBundle::FOSCBundle(const TSharedRef<UE::OSC::IPacket>& InPacket)
	: Packet(InPacket)
{
}

void FOSCBundle::SetPacket(TSharedPtr<UE::OSC::IPacket>& InPacket)
{
	using namespace UE::OSC;

	check(InPacket->IsBundle());
	Packet = TSharedRef<IPacket>(InPacket.Get());
}

void FOSCBundle::SetPacket(const TSharedRef<UE::OSC::IPacket>& InPacket)
{
	check(InPacket->IsBundle());
	Packet = InPacket;
}

const TSharedPtr<UE::OSC::IPacket>& FOSCBundle::GetPacket() const
{
	static TSharedPtr<UE::OSC::IPacket> PacketPtr;
	PacketPtr = TSharedPtr<UE::OSC::IPacket>(&Packet.Get());
	return PacketPtr;
}

const TSharedRef<UE::OSC::IPacket>& FOSCBundle::GetPacketRef() const
{
	return Packet;
}
