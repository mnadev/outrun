/**
 * protocol.test.js - The AppMessage keys and commands agree everywhere.
 *
 * Both sides use raw integer keys, append-only, in package.json's order:
 * comm.c's enum (watch), index.js's Keys (phone) and watch_commands.js (the
 * keys the phone reads from the watch); the commands are comm.h's CMD_* and
 * watch_commands.js's Commands. A key out of step silently drops data, so
 * this reads the sources and compares them.
 */
var fs = require('fs');
var path = require('path');
var WatchCommands = require('../watch_commands');

var APP = path.join(__dirname, '..', '..', '..'); // outrun/

function read(rel) {
  return fs.readFileSync(path.join(APP, rel), 'utf8');
}

function pairs(text, pattern) {
  var out = {};
  var m;
  while ((m = pattern.exec(text)) !== null) {
    out[m[1]] = Number(m[2]);
  }
  return out;
}

var messageKeys = JSON.parse(read('package.json')).pebble.messageKeys;

describe('AppMessage protocol', function () {
  test('package.json lists each key once', function () {
    expect(new Set(messageKeys).size).toBe(messageKeys.length);
  });

  test("index.js Keys are package.json's, in order", function () {
    var block = /var Keys = \{([\s\S]*?)\};/.exec(read('src/pkjs/index.js'))[1];
    var keys = pairs(block, /(\w+):\s*(\d+)/g);
    var expected = {};
    messageKeys.forEach(function (name, i) { expected[name] = i; });
    expect(keys).toEqual(expected);
  });

  test("comm.c's enum is package.json's, in order", function () {
    var keys = pairs(read('src/c/comm.c'), /KEY_(\w+)\s*=\s*(\d+)/g);
    var expected = {};
    messageKeys.forEach(function (name, i) { expected[name] = i; });
    expect(keys).toEqual(expected);
  });

  test('the phone reads exactly the keys the watch sends it', function () {
    // GPS_STATE and the rest go phone -> watch only.
    expect(Object.keys(WatchCommands.MessageKeys).sort())
      .toEqual(['COMMAND', 'RUN_SUMMARY', 'TARGET_PACE']);
    Object.keys(WatchCommands.MessageKeys).forEach(function (name) {
      expect(WatchCommands.MessageKeys[name]).toBe(messageKeys.indexOf(name));
    });
  });

  test("the commands are comm.h's", function () {
    var commands = pairs(read('src/c/comm.h'), /#define CMD_(\w+)\s+(\d+)/g);
    expect(WatchCommands.Commands).toEqual(commands);
  });
});
