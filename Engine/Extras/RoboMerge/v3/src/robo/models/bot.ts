// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

var mongoose = require('mongoose');

/**
 * Bot schema
 */
var botSchema = new mongoose.Schema({
  botname: { type: String, index: true },
  nodename: { type: String, index: true },
  details: {  }
});

module.exports = mongoose.model('Bot', botSchema);
