// Builders + validation for the watch's config-bearing bus commands. Topics and argument bounds are
// taken from the firmware service handlers (armory_service.cpp decodeSubmode/decodeU16,
// capture_service.cpp band check, etc.), so a command the companion builds is one the watch accepts.
//
// These produce plain { topic, args } objects ready for the R8c wire codec: integer arguments are
// BigInt so they serialize as ferrum int64 (the firmware decoders read int64), never as double.

export const SUBMODES = Object.freeze([
  'Watchlist', 'Foxhunter', 'FlockWatch', 'DroneWatch', 'BleSurvey', 'Sentinel', 'TrackerWatch',
]);
export const BAND = Object.freeze({ Ble: 1, Wifi24: 2 });

function cmd(topic, args = {}) {
  return { topic, args };
}

function requireSubmode(submode) {
  // Mirrors decodeSubmode: integer in [0, Submode::TrackerWatch == 6].
  if (!Number.isInteger(submode) || submode < 0 || submode > SUBMODES.length - 1) {
    throw new Error(`submode must be an integer 0..${SUBMODES.length - 1}`);
  }
}

export function armoryEnable(submode) {
  requireSubmode(submode);
  return cmd('armory.enable', { submode: BigInt(submode) });
}
export function armoryDisable(submode) {
  requireSubmode(submode);
  return cmd('armory.disable', { submode: BigInt(submode) });
}
export function armoryEnableAll() {
  return cmd('armory.enable_all');
}
export function armoryDisableAll() {
  return cmd('armory.disable_all');
}

export function captureStart(band, channel) {
  if (band !== BAND.Ble && band !== BAND.Wifi24) throw new Error('band must be Ble(1) or Wifi24(2)');
  if (!Number.isInteger(channel) || channel < 0 || channel > 0xffff) {
    throw new Error('channel must be a u16'); // mirrors decodeU16
  }
  return cmd('capture.start', { band: BigInt(band), channel: BigInt(channel) });
}
export function captureStop() {
  return cmd('capture.stop');
}

// Tier-3 on the watch: the companion only REQUESTS these; the watch gates them behind the
// crown-hold confirmation latch. The returned command is the request, not an authorization.
export function configSeal() {
  return cmd('config.seal');
}
export function sealLog() {
  return cmd('security.seal_log');
}

export function wellnessSnapshot() {
  return cmd('wellness.snapshot');
}
export function wellnessBaselineReset() {
  return cmd('wellness.baseline.reset');
}
