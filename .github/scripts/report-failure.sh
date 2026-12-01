#!/usr/bin/env bash
# Post the tail of whatever log exists to the commit as a comment.
#
# Why: the run log lives behind results-receiver.actions.githubusercontent.com, which some
# environments cannot reach at all. The commit comment comes from api.github.com and is readable
# anywhere `gh` is, so a red run still tells you *why* it is red instead of just that it is.
#
# Usage: report-failure.sh <job-name> [heading]
# The heading defaults to "CI failure on ..."; the emulator job passes its own so that a *passing* run
# still publishes what it observed. "The APK launched" is a claim that should come with evidence.
set -u

job="${1:-ci}"
heading="${2:-CI failure on}";
repo="${GITHUB_REPOSITORY:?}"
sha="${GITHUB_SHA:?}"
token="${GITHUB_TOKEN:-${GH_TOKEN:-}}"
if [ -z "$token" ]; then echo "no token available for the failure report"; exit 0; fi

log=""
for candidate in build.log configure.log test.log shaders.log apk-build.log package.log release.log emulator.log emulator-summary.log template-configure.log template-build.log template-run.log template.log; do
    if [ -f "$candidate" ]; then
        log+=$'\n'"### $candidate"$'\n\n```\n'
        if [ "$candidate" = "emulator-summary.log" ]; then
            log+="$(cat "$candidate" | head -n 200)"
        elif [ "$candidate" = "emulator.log" ]; then
            log+="$(grep -E '=====|SakuraEngine|FATAL|signal|Abort|alive|dead|backtrace|#0[0-9]' "$candidate" | tail -n 120)"
        else
            log+="$(grep -E -i 'error|warning C|undefined reference|cannot find|FAILED|fatal' "$candidate" | tail -n 60)"
        fi
        log+=$'\n```\n'
        # The grep can miss the interesting line when the compiler words it differently; the raw
        # tail costs nothing and is often the thing that actually explains the failure.
        log+=$'\n<details><summary>raw tail of '"$candidate"'</summary>\n\n```\n'
        log+="$(tail -n 40 "$candidate")"
        log+=$'\n```\n</details>\n'
    fi
done

if [ -z "${log//[$'\n' ]/}" ]; then
    log=$'\nNo log files were produced — the failure happened before the first build command.\n'
fi

json_escape() {
    if command -v python3 >/dev/null 2>&1; then python3 -c 'import json,sys; print(json.dumps({"body": sys.stdin.read()}))'
    elif command -v python >/dev/null 2>&1; then python -c 'import json,sys; print(json.dumps({"body": sys.stdin.read()}))'
    else sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' | tr -d '\r' | sed -e '1s/^/{"body":"/' -e '$s/$/"}/' | tr '\n' ' '
    fi
}

body=$(printf '%s **%s** for %s\n%s' "$heading" "$job" "$sha" "$log" | head -c 60000)

curl -sS -X POST \
    -H "Authorization: Bearer ${token}" \
    -H "Accept: application/vnd.github+json" \
    "https://api.github.com/repos/${repo}/commits/${sha}/comments" \
    -d "$(printf '%s' "$body" | json_escape)" \
    > /dev/null || echo "could not post failure report"
