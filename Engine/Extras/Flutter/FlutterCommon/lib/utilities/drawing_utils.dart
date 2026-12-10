// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:flutter/material.dart';

/// Align a canvas to the nearest pixel. This can prevent some shapes from rendering in ugly/lopsided ways.
void pixelAlignCanvas(Canvas canvas) {
  final canvasMatrix = Matrix4.fromFloat64List(canvas.getTransform());
  canvas.translate(0, -(canvasMatrix.getTranslation().y % 1));
}
