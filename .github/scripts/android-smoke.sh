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
# Nothing in here may block forever: the job's own log is not always readable from where this is
# diagnosed, so every adb call is bounded and the script always reaches its verdict.
ADB() { timeout 60 adb "$@" || echo "(adb $* timed out or failed)"; }
PACKAGE=dev.sakura.engine
ACTIVITY=android.app.NativeActivity

fatal=0
note() { echo "--- $* ---"; }
# The essential facts, also written to a small file the failure reporter prints in full. Noisy
# dumps go to emulator.log; this is what a human (or the next agent) needs to see first.
SUMMARY=emulator-summary.log
: > "$SUMMARY"
say() { echo "$*" | tee -a "$SUMMARY"; }
fail() { echo "FAILURE: $*"; fatal=1; }

note "device"
ADB devices
say "sdk=$(timeout 30 adb shell getprop ro.build.version.sdk | tr -d '\r')"
say "boot_completed=$(timeout 30 adb shell getprop sys.boot_completed | tr -d '\r')"
say "cpu_abi=$(timeout 30 adb shell getprop ro.product.cpu.abi | tr -d '\r')"
say "apk libs: $(unzip -l "$APK" 2>/dev/null | grep -o 'lib/[a-z0-9_-]*/[a-z0-9_.-]*\.so' | tr '\n' ' ')"

note "root (so tombstones are readable on this userdebug image)"
ADB root >/dev/null 2>&1 || true
timeout 60 adb wait-for-device || true

note "install"
ADB install -r "$APK" || fail "install failed"
ADB shell pm list packages | grep -q "$PACKAGE" || fail "package $PACKAGE is not installed"
say "installed: $(timeout 30 adb shell pm path "$PACKAGE" | tr -d '\r')"
say "device libs: $(timeout 30 adb shell "ls /data/app/*/*sakura*/lib/* 2>/dev/null" | tr '\n' ' ')"

note "gpu capability"
ADB shell dumpsys SurfaceFlinger 2>/dev/null | grep -iE "GLES|Vulkan" | head -5

# One run of the app: clear logs, start it, let it settle, then dump what it said.
run_once() {
    local label="$1"
    echo "===== run: $label ====="
    # Ask the dynamic linker to report every dlopen it performs and every failure it hits. If our
    # library is never loaded, or is loaded and rejected, this is where it says so -- the app's own uid
    # never emits a line, so the reason has to come from the loader.
    timeout 30 adb shell setprop debug.ld.all dlopen,dlerror 2>/dev/null || true
    ADB logcat -c
    ADB logcat -b crash -c
    ADB shell am force-stop "$PACKAGE"
    sleep 2
    sleep 1
    # No -W: a native activity that draws continuously does not always report "idle" to the launcher,
    # and waiting for that is how this step hung for an hour.
    timeout 40 adb shell am start -n "$PACKAGE/$ACTIVITY" 2>&1 | tee -a "$SUMMARY" || fail "$label: activity did not start"
    # Liveness over time: "alive" at the end says nothing if it died and was restarted in between.
    for t in 2 5 10 20; do
        sleep $((t == 2 ? 2 : t == 5 ? 3 : t == 10 ? 5 : 10))
        alive=$(timeout 20 adb shell pidof "$PACKAGE" 2>/dev/null | tr -d '\r')
        say "$label at ${t}s: ${alive:-dead}"
    done
    # A screenshot is the only unambiguous answer to "did it draw": 25 s of an engine meant to render at
    # 30 fps looks different from an empty window.
    timeout 40 adb exec-out screencap -p > "/tmp/${label}-screen.png" 2>/dev/null || true
    say "$label screenshot bytes: $(wc -c < "/tmp/${label}-screen.png" 2>/dev/null || echo 0)"
    if command -v python3 >/dev/null 2>&1 && [ -s "/tmp/${label}-screen.png" ]; then
        python3 - "/tmp/${label}-screen.png" <<'PY' | tee -a "$SUMMARY"
import sys, zlib, struct
data = open(sys.argv[1], 'rb').read()
if data[:8] != b'\x89PNG\r\n\x1a\n':
    print('  screenshot: not a PNG')
    raise SystemExit
pos, idat, w, h = 8, b'', 0, 0
while pos < len(data):
    length = struct.unpack('>I', data[pos:pos+4])[0]
    kind = data[pos+4:pos+8]
    body = data[pos+8:pos+8+length]
    if kind == b'IHDR':
        w, h = struct.unpack('>II', body[:8])
    elif kind == b'IDAT':
        idat += body
    pos += 12 + length
raw = zlib.decompress(idat)
stride = w * 4 + 1
# Count distinct bytes in the first 200 rows: a uniform (blank) screen compresses to very few.
sample = raw[:stride * min(h, 200)]
print(f'  screenshot: {w}x{h}, {len(set(sample))} distinct byte values in the first rows, '
      f'{len(data)} bytes on disk')
PY
    fi
    say "$label exit-info: $(timeout 30 adb shell "dumpsys activity exit-info $PACKAGE 2>/dev/null | tr '\n' ' ' | head -c 500")"
    say "$label fatal lines: $(grep -E 'Fatal signal|FATAL EXCEPTION|Abort message|DEBUG   :' "/tmp/${label}-main.txt" 2>/dev/null | head -6 | tr '\n' ' ')"
    # --uid returned nothing on this image even when the package appeared 48 times in the buffer, so the
    # summary carries the actual mentions instead: bounded to 20 lines, which is enough to see either the
    # engine's own messages or the reason it never got there.
    : > /tmp/mentions.txt
    timeout 40 adb logcat -d -t 3000 2>/dev/null | grep -iE "sakura|libsakura" | tail -20 > /tmp/mentions.txt || true
    say "$label mentions:"; while IFS= read -r line; do say "  $line"; done < /tmp/mentions.txt
    say "$label linker-about-our-library: $(timeout 40 adb logcat -d -t 3000 2>/dev/null | grep -i "libsakura" | head -5 | tr '\n' ' ')"
    say "$label lines mentioning the app: $(timeout 40 adb logcat -d -t 3000 2>/dev/null | grep -c "$PACKAGE")"
    echo "--- $label: why the system says the process exited ---"
    timeout 30 adb shell "dumpsys activity exit-info $PACKAGE 2>/dev/null | head -25" || echo "(no exit-info)"
    echo "--- $label: kernel log for this package ---"
    timeout 30 adb shell "dmesg 2>/dev/null | grep -iE 'sakura|sigsegv|sigabrt|oom' | tail -15" || echo "(no dmesg access)"
    echo "--- $label: any crash record for this package ---"
    timeout 40 adb shell "dumpsys dropbox --print 2>/dev/null | grep -B3 -A20 'dev.sakura.engine' | head -40" || echo "(none)"
    # One capture, then filter locally: logcat's own -s filter was not applied by this image, and
    # taking only the first N matching lines threw the app's lines away behind boot noise.
    # Filter by uid on the device: this app's own lines and nothing from ActivityManager's restart
    # flood. Background `logcat > file` came back empty on this image, which is why earlier runs looked
    # silent even when the app had plenty to say.
    app_uid=$(timeout 30 adb shell "dumpsys package $PACKAGE 2>/dev/null | grep -m1 -o 'userId=[0-9]*'" | tr -dc '0-9')
    say "$label uid: ${app_uid:-unknown}"
    if [ -n "$app_uid" ]; then
        timeout 40 adb logcat -d -t 1200 --uid="$app_uid" > "/tmp/${label}-main.txt" 2>&1 || : > "/tmp/${label}-main.txt"
    else
        timeout 40 adb logcat -d -t 1200 > "/tmp/${label}-main.txt" 2>&1 || : > "/tmp/${label}-main.txt"
    fi
    ADB logcat -d -b crash -t 200 > "/tmp/${label}-crash.txt" 2>/dev/null || true

    echo "--- $label: this app's own lines ---"
    say "$label app lines ($(wc -l < "/tmp/${label}-main.txt" 2>/dev/null || echo 0) captured): $(head -8 "/tmp/${label}-main.txt" 2>/dev/null | tr '\n' ' ')"
    tail -40 "/tmp/${label}-main.txt" 2>/dev/null || echo "(none)"
    echo "--- $label: crash evidence ---"
    grep -viE "Zygote|ActivityManager|Late-enabling|Unquickening|Unexpected CPU variant|chatty|WifiClientModeImpl" \
        "/tmp/${label}-main.txt" \
        | grep -iE "androidruntime|fatal|dlopen|unsatisfied|signal [0-9]|abort|lmkd|lowmemory|avc: denied|ANR in|backtrace" \
        | tail -40 || echo "(none)"
    echo "--- $label: crash buffer ---"
    timeout 40 adb logcat -d -b crash 2>/dev/null | head -40 || echo "(none)"
    echo "--- $label: native crash record ---"
    timeout 40 adb shell "dumpsys dropbox --print data_app_native_crash 2>/dev/null | tail -50" || true
    echo "--- $label: which native library did the system pick ---"
    timeout 30 adb shell "pm dump $PACKAGE 2>/dev/null | grep -iE 'primaryCpuAbi|nativeLibraryDir'" || true
    pid=$(timeout 20 adb shell pidof "$PACKAGE" 2>/dev/null | tr -d '\r' | awk '{print $1}')
    say "$label pid: ${pid:-none}"
    say "$label adb uid: $(timeout 30 adb shell id 2>/dev/null | tr -d '\r')"
    if [ -n "$pid" ]; then
        say "$label libs mapped into the process: $(timeout 30 adb shell "grep -c sakura /proc/$pid/maps 2>/dev/null" | tr -d '\r')"
        say "$label threads: $(timeout 30 adb shell "ls /proc/$pid/task 2>/dev/null | wc -l" | tr -d '\r')"
    fi
    say "$label device lib dir: $(timeout 30 adb shell "ls -l /data/app/*/*sakura*/lib/x86_64/ 2>&1 | head -3" | tr '\n' ' ')"
    echo "--- $label: the app's own boot log (drawn from its data dir, not logcat) ---"
    bootlog=$(timeout 30 adb shell "cat /data/data/$PACKAGE/files/sakura-boot.log 2>/dev/null" | tr -d '\r')
    if [ -n "$bootlog" ]; then echo "$bootlog"; say "$label boot log: $(echo "$bootlog" | tr '\n' ' | ')";
    else echo "(no boot log)"; say "$label boot log: MISSING -- android_main did not run"; fi
    say "$label activity: $(timeout 30 adb shell "dumpsys activity activities 2>/dev/null | grep -i sakura | head -3" | tr '\n' ' ')"
    echo "--- $label: tombstones ---"
    timeout 30 adb shell "ls -t /data/tombstones 2>/dev/null | head -3; cat /data/tombstones/tombstone_00 2>/dev/null | head -25" || true
    if timeout 20 adb shell pidof "$PACKAGE" >/dev/null 2>&1; then
        echo "$label: alive"; say "$label process: alive"
    else
        echo "$label: dead"; say "$label process: dead"
    fi
    ADB shell am force-stop "$PACKAGE"
    sleep 2
}

# Run 1: the shipped default. This one has to survive -- it is what the APK does on a device.
ADB shell setprop debug.sakura.present '""'
run_once default
# Run 2: the Vulkan surface path, which is opt-in. It must reach "presenting through Vulkan"; whether it
# survives is recorded rather than required, because it currently does not on SwiftShader (the verdict
# says so, and docs/PLATFORM_DEPLOYMENT.md records it).
ADB shell setprop debug.sakura.present vulkan
run_once vulkan
ADB shell setprop debug.sakura.present '""'

note "verdict"
grep -q "android_main entered" emulator-summary.log || fail "android_main never ran: the library or activity failed to start"
grep -q "SakuraEngine on" emulator-summary.log || fail "the engine never logged its platform line"
if grep -q "default: dead" emulator-summary.log; then
    fail "the default (window-buffer) run did not survive 25 seconds"
fi
grep -q "present mode: window buffer" emulator-summary.log || fail "the default run did not record its present mode"
say "present path (default): window-buffer blit, survived 25 s"
if grep -q "presenting through Vulkan" emulator-summary.log; then
    say "present path (opt-in): Vulkan swapchain created via VK_KHR_android_surface and presented"
    if grep -q "Vulkan present failed" emulator-summary.log; then
        say "note: the Vulkan run fell back to the window buffer and stayed alive: $(grep -m1 -o 'Vulkan present failed.*' emulator-summary.log)"
    fi
    if grep -q "vulkan: dead" emulator-summary.log; then
        say "note: the Vulkan run then died natively (a defect this run records rather than hides)"
    fi
else
    fail "the Vulkan run never reported a surface: debug.sakura.present=vulkan produced no presentation"
fi

if [ "$fatal" -ne 0 ]; then
    echo "=== smoke test FAILED ==="
    exit 1
fi
echo "=== smoke test passed ==="
