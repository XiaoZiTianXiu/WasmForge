// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import Foundation
import WebRTC

/**
 * A wrapped WebRTC MediaStreamTrack which can be referred to in Flutter.
 * These tracks are generated and disposed of automatically by WebRTC, so this is just a thin wrapper adding an index.
 */
class FlutterRtcMediaStreamTrack: WrappedIdObject<RTCMediaStreamTrack> {}
