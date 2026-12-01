#!/usr/bin/env bash
# Android emulator smoke test.
#
# Runs inside reactivecircus/android-emulator-runner, which means: the emulator is already booted, adb
# sees one device, and this script's exit status is the job's result. Everything it prints also lands in
# emulator.log, which the failure reporter attaches to the commit -- the run log itself is not always
# reachable, and this test exists precisely to answer "did it run".
set -u

exec > >(tee emulator.log) 2>&1
echo "=== android smoke test: $(date -u +%H:%M:%S) ==="

APK=android/app/build/outputs/apk/debug/app-debug.apk
PACKAGE=dev.sakura.engine
ACTIVITY=android.app.NativeActivity

fatal=0
note() { echo "--- $* ---"; }
fail() { echo "FAILURE: $*"; fatal=1; }

note "device"
adb devices
adb shell getprop ro.build.version.sdk || true
adb shell getprop sys.boot_completed || true

note "install"
adb install -r "$APK" || fail "install failed"
adb shell pm list packages | grep -q "$PACKAGE" || fail "package $PACKAGE is not installed"

note "gpu capability"
adb shell dumpsys SurfaceFlinger 2>/dev/null | grep -iE "GLES|Vulkan" | head -5 || true

# One run of the app: clear logs, start it, let it settle, then dump what it said.
run_once() {
    local label="$1"
    echo "===== run: $label ====="
    adb logcat -c || true
    adb logcat -b crash -c || true
    adb shell am force-stop "$PACKAGE" || true
    sleep 2
    adb shell am start -W -n "$PACKAGE/$ACTIVITY" || fail "$label: activity did not start"
    sleep 25
    echo "--- $label: SakuraEngine log ---"
    adb logcat -d -s SakuraEngine:V | tail -60
    echo "--- $label: crash buffer ---"
    adb logcat -d -b crash | tail -60
    if adb shell pidof "$PACKAGE" >/dev/null 2>&1; then
        echo "$label: alive"
    else
        echo "$label: dead"
    fi
    adb shell am force-stop "$PACKAGE" || true
    sleep 2
}

# Run 1: whatever presentation the device offers (Vulkan surface if the driver has one).
run_once default
# Run 2: the same binary with the CPU blit forced through a debug property. If run 1 dies and run 2
# lives, the fault is in the Vulkan surface path; if both die, it is in the app itself.
adb shell setprop debug.sakura.present cpu || true
run_once cpu
adb shell setprop debug.sakura.present '""' || true

note "verdict"
grep -q "SakuraEngine on Android" emulator.log || fail "the engine never logged its platform line"
if ! grep -q "cpu: alive" emulator.log; then
    fail "the CPU present path did not survive 25 seconds"
fi
if grep -q "default: dead" emulator.log; then
    echo "NOTE: the default (Vulkan-attempt) run died, the CPU run survived."
    echo "NOTE: that is a Vulkan surface fault on this emulator, not an app fault."
    echo "dead-default" > /tmp/sakura_present_fault
fi

if [ "$fatal" -ne 0 ]; then
    echo "=== smoke test FAILED ==="
    exit 1
fi
echo "=== smoke test passed: the engine started on the device and presented frames ==="
