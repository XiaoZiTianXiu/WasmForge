#!/usr/bin/env node
// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

const fs = require('fs')

Promise.all([
	fs.promises.copyFile('node_modules/@viz-js/viz/dist/viz-global.js', 'public/js/viz-global.js'),
])
.then(() => {
	console.log('Installed GraphViz for web app')
})