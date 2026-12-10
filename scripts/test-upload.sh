#!/bin/sh
# End-to-end test of the Diagnostics upload (GitHub flow: credentials check, upload, every failure; public relay flow: send, headers,
# e-mail, 403/500/413/network failure with the SD fallback, size limit, save to SD, game status) against tests/fake_github.py and
# tests/fake_relay.py, inside the PC image. No real GitHub and never the live relay (the CLI refuses a non-local relay).
. "$(dirname "$0")/lib.sh"
tools/project-conf-header.sh project.conf build-host/gen/ffsm_project_conf.h
docker run --rm -u "$U" -v "$ROOT":/work -w /work -e HOME=/tmp -e APP_ID="$APP_ID" -e TITLES="${TITLES:-}" -e TITLE_ID="$TITLE_ID" -e NO_PROXY=127.0.0.1,localhost -e no_proxy=127.0.0.1,localhost "$PC_IMAGE" sh -c '
set -eu
T=/tmp/uptest; A=$T/pc_sdmc/switch/ffsm/$APP_ID; rm -rf $T; mkdir -p $T/out $T/pc_sdmc/atmosphere/crash_reports $T/pc_sdmc/atmosphere/fatal_reports $T/pc_sdmc/atmosphere/fatal_errors $A
NOW=$(date -u +%s)   # report names start with the UTC time: the upload only sends the last 24 hours
printf "crash A" > $T/pc_sdmc/atmosphere/crash_reports/0${NOW}_a.log
printf "crash B" > $T/pc_sdmc/atmosphere/crash_reports/0$((NOW + 1))_b.log
printf "old"     > $T/pc_sdmc/atmosphere/crash_reports/01000000000_old.log
printf "fatal"   > $T/pc_sdmc/atmosphere/fatal_reports/0${NOW}_c.log
printf "bin"     > $T/pc_sdmc/atmosphere/fatal_errors/report_1.bin
SRC="framework/app/diag_upload.cpp framework/app/config_file.cpp framework/app/http_curl.cpp framework/app/platform_pc.cpp framework/core/src/*.cpp game/src/*.cpp"
INC="-Iframework/core/include -Iframework/app -Igame/include -Igame/generated -Ibuild-host/gen"
g++ -std=c++17 -Wall $INC cli/diag_upload_cli.cpp $SRC -lcurl -o $T/cli
g++ -std=c++17 -Wall $INC cli/diag_check_cli.cpp $SRC -lcurl -o $T/check
python3 tests/fake_github.py 8099 $T/out TESTTOKEN & SRV=$!
mkdir -p $T/rout $T/rout500 $T/rout413
python3 tests/fake_relay.py 8097 $T/rout ffsm-switch-diag-v1 & RELAY=$!
python3 tests/fake_relay.py 8096 $T/rout500 ffsm-switch-diag-v1 500 & RELAY500=$!
python3 tests/fake_relay.py 8095 $T/rout413 ffsm-switch-diag-v1 413 & RELAY413=$!
sleep 1
cfg() { printf "{\"github_repo\":\"me/repo\",\"github_token\":\"%s\",\"api_base\":\"http://127.0.0.1:%s\",\"author_name\":\"yurigm1\",\"author_email\":\"1+yurigm1@users.noreply.github.com\"}" "$1" "$2" > $A/config.json; }
cd $T
echo "--- 1. correct token"; cfg TESTTOKEN 8099; ./cli | tee r1.txt; grep -q "^OK" r1.txt
Z=$(ls out/diag-*.zip); unzip -tq "$Z" >/dev/null && echo "zip valid: $(unzip -Z1 "$Z" | tr "\n" " ")"
unzip -Z1 "$Z" | grep -q "^info.txt$"; unzip -Z1 "$Z" | grep -q "_b.log$"; unzip -Z1 "$Z" | grep -q "^fatal_errors/report_1.bin$"
if unzip -Z1 "$Z" | grep -q "_old.log$"; then echo "FAIL: a report older than 24 h was uploaded"; exit 1; fi
python3 -c "import json;m=json.load(open(\"out/last_request.json\"));print(\"request:\",m[\"path\"],m[\"branch\"],m[\"committer\"][\"name\"],m[\"headers\"].get(\"User-Agent\"))"
echo "--- 2. wrong token"; cfg WRONG 8099; ./cli | tee r2.txt; grep -q "401" r2.txt
echo "--- 3. server down"; cfg TESTTOKEN 8098; ./cli | tee r3.txt; grep -q "network error" r3.txt
echo "--- 4. no config: the relay is the default target, and this tool refuses the live one"; rm $A/config.json; ./cli | tee r4.txt; grep -q "refusing to use the live relay" r4.txt
echo "--- 5. credentials check (read only)"
cfg TESTTOKEN 8099; ./check | tee r5.txt; grep -q "^OK: Credentials OK" r5.txt
cfg WRONG 8099; ./check | tee r6.txt; grep -q "401" r6.txt
printf "{\"github_repo\":\"me/repo\",\"github_token\":\"TESTTOKEN\",\"branch\":\"nope\",\"api_base\":\"http://127.0.0.1:8099\"}" > $A/config.json; ./check | tee r7.txt; grep -q "404" r7.txt
printf "{\"save_mode\":\"append\"}" > $A/config.json; ./check | tee r8.txt; grep -q "^OK: No credentials needed" r8.txt   # relay target
printf "{\"github_repo\":\"me/repo\"}" > $A/config.json; ./check | tee r8b.txt; grep -q "^OK: No credentials needed" r8b.txt   # a repo without a token is still the relay
./cli | tee r9.txt; grep -q "refusing to use the live relay" r9.txt   # save_mode / a repo alone never enable the GitHub flow
echo "--- 6. save files in the bundle (single title: saves/<file>; multi-title: saves/<TITLE_ID>/<file> for every game)"
SV=$T/saves; rm -rf $SV; mkdir -p $SV
latest() { ls -t out/diag-*.zip | head -n1; }
if [ -z "${TITLES:-}" ]; then
  printf s1 > $SV/slot01; printf s2 > $SV/slot02
  cfg TESTTOKEN 8099; sleep 1; FFSM_SAVES_DIR=$SV ./cli --saves | tee r10.txt; grep -q "^OK" r10.txt
  Z=$(latest); unzip -Z1 "$Z" | grep -q "^saves/slot01$"; unzip -Z1 "$Z" | grep -q "^saves/slot02$"
  if unzip -p "$Z" info.txt | grep -q "saves included"; then echo "FAIL: single-title info.txt must not list games"; exit 1; fi
else
  IDS=$(echo "$TITLES" | tr ";" "\n" | cut -d"|" -f1)
  FIRST=$(echo "$IDS" | head -n1); LAST=$(echo "$IDS" | tail -n1)
  FIRSTSHORT=$(echo "$TITLES" | tr ";" "\n" | head -n1 | cut -d"|" -f3); [ -n "$FIRSTSHORT" ] || FIRSTSHORT=$(echo "$TITLES" | tr ";" "\n" | head -n1 | cut -d"|" -f2)
  for id in $IDS; do [ "$id" = "$LAST" ] && continue; mkdir -p $SV/$id; printf "slot of $id" > $SV/$id/slot01; printf "cfg of $id" > $SV/$id/settings; done
  cfg TESTTOKEN 8099; sleep 1; FFSM_SAVES_DIR=$SV ./cli --saves | tee r10.txt; grep -q "^OK" r10.txt
  Z=$(latest); echo "zip: $(unzip -Z1 "$Z" | grep ^saves/ | tr "\n" " ")"
  unzip -Z1 "$Z" | grep -q "^saves/$FIRST/slot01$"
  if unzip -Z1 "$Z" | grep -q "^saves/$LAST/"; then echo "FAIL: a game without save data was included"; exit 1; fi
  if unzip -Z1 "$Z" | grep -q "^saves/[^/]*$"; then echo "FAIL: flat saves/<file> in a multi-title bundle"; exit 1; fi
  unzip -p "$Z" info.txt | tee i10.txt; grep -q "^saves included: " i10.txt; grep -q "^saves skipped: .*no save data" i10.txt
  echo "--- 6b. diag_save_titles restricts the games"
  printf "{\"github_repo\":\"me/repo\",\"github_token\":\"TESTTOKEN\",\"api_base\":\"http://127.0.0.1:8099\",\"diag_save_titles\":[\"%s\"]}" "$FIRSTSHORT" > $A/config.json
  sleep 1; FFSM_SAVES_DIR=$SV ./cli --saves | tee r11.txt; grep -q "^OK" r11.txt
  Z=$(latest); unzip -Z1 "$Z" | grep "^saves/" | grep -qv "^saves/$FIRST/" && { echo "FAIL: other games included"; exit 1; } || true
  unzip -Z1 "$Z" | grep -q "^saves/$FIRST/slot01$"; unzip -p "$Z" info.txt | grep -q "^saves included: "
  if unzip -p "$Z" info.txt | grep -q "saves skipped"; then echo "FAIL: skipped line for an unlisted game"; exit 1; fi
  echo "--- 6c. diag_save_titles: [] sends no saves"
  printf "{\"github_repo\":\"me/repo\",\"github_token\":\"TESTTOKEN\",\"api_base\":\"http://127.0.0.1:8099\",\"diag_save_titles\":[]}" > $A/config.json
  sleep 1; FFSM_SAVES_DIR=$SV ./cli --saves | tee r12.txt; grep -q "^OK" r12.txt
  Z=$(latest); if unzip -Z1 "$Z" | grep -q "^saves/"; then echo "FAIL: saves sent with an empty list"; exit 1; fi
fi
echo "--- 7. public relay (no token): send, headers, e-mail, stored zip"
LAST=$T/rout/last_request.json
rcfg() { printf "{\"diag_relay_url\":\"http://127.0.0.1:%s/\"%s}" "$1" "${2:-}" > $A/config.json; }
hdr() { python3 -c "import json,sys;h=json.load(open(sys.argv[1]))[\"headers\"];print(h.get(sys.argv[2],\"<none>\"))" "$LAST" "$2"; }
rm -rf $A/diagnostics; rm -f $LAST $T/rout/diag-*.zip
rcfg 8097 ",\"diag_contact_email\":\"me@users.noreply.github.com\""; sleep 1; ./cli | tee r20.txt; grep -q "^OK: Sent successfully" r20.txt
python3 -c "import json;m=json.load(open(\"$LAST\"));assert m[\"method\"]==\"POST\" and m[\"magic\"]==\"504b0304\",m"
[ "$(hdr $LAST Content-Type)" = "application/zip" ]; [ "$(hdr $LAST X-App-ID)" = "$APP_ID" ]; [ "$(hdr $LAST X-App-Signature)" = "ffsm-switch-diag-v1" ]
[ "$(hdr $LAST X-Report-Email)" = "me@users.noreply.github.com" ]; [ "$(hdr $LAST X-App-Version)" != "<none>" ]
RZ=$(ls $T/rout/diag-*.zip | head -n1); unzip -tq "$RZ" >/dev/null; unzip -Z1 "$RZ" | grep -q "^info.txt$"; unzip -Z1 "$RZ" | grep -q "_b.log$"
unzip -p "$RZ" info.txt | tee i20.txt; grep -q "^contact email (optional, for follow-up only): me@users.noreply.github.com" i20.txt
grep -q "=== Supported Titles Status ===" i20.txt; grep -q "Base installed: " i20.txt; grep -q "Save data present: " i20.txt
[ ! -d $A/diagnostics ] || { echo "FAIL: a successful send also wrote to the SD card"; exit 1; }
echo "--- 7b. no e-mail / invalid e-mail: no X-Report-Email header, no contact line"
rm -f $LAST; rcfg 8097; ./cli | grep -q "^OK"; [ "$(hdr $LAST X-Report-Email)" = "<none>" ]
rm -f $LAST; rcfg 8097 ",\"diag_contact_email\":\"a b@c.d\""; ./cli | grep -q "^OK"; [ "$(hdr $LAST X-Report-Email)" = "<none>" ]
if unzip -p "$(ls -t $T/rout/diag-*.zip | head -n1)" info.txt | grep -q "contact email"; then echo "FAIL: invalid e-mail in info.txt"; exit 1; fi
echo "--- 7c. relay refuses / fails: the zip is saved to the SD card instead"
fallback() {  # $1 = expected text in the message
  grep -q "^FAILED: Not sent: .*$1" r21.txt; grep -q "Saved to SD instead: .*diagnostics/diag-" r21.txt; grep -q "Attach this zip when opening an issue" r21.txt
  SDZ=$(ls -t $A/diagnostics/diag-*.zip | head -n1); unzip -tq "$SDZ" >/dev/null; unzip -Z1 "$SDZ" | grep -q "^info.txt$"
}
rcfg 8097 ",\"diag_relay_signature\":\"wrong\""; ./cli | tee r21.txt; fallback 403
rcfg 8096; ./cli | tee r21.txt; fallback 500
rcfg 8095; ./cli | tee r21.txt; fallback 413
rcfg 8094; ./cli | tee r21.txt; fallback "network error"
echo "--- 7d. save to SD only (no network call)"
rm -rf $A/diagnostics; rm -f $LAST; rcfg 8097; ./cli --sd | tee r22.txt; grep -q "^OK: Saved to SD: .*diagnostics/diag-.*\.zip" r22.txt
[ ! -f $LAST ] || { echo "FAIL: --sd contacted the relay"; exit 1; }
unzip -tq "$(ls $A/diagnostics/diag-*.zip | head -n1)" >/dev/null
echo "--- 7e. over 25 MB: screenshots/saves are dropped first, the rest is sent"
BIGDIR=$SV; [ -z "${TITLES:-}" ] || BIGDIR=$SV/$(echo "$TITLES" | cut -d"|" -f1)
mkdir -p $BIGDIR; head -c 27000000 /dev/urandom > $BIGDIR/bigfile
rm -f $LAST $T/rout/diag-*.zip; rcfg 8097; FFSM_SAVES_DIR=$SV ./cli --saves | tee r23.txt; grep -q "^OK: Sent successfully" r23.txt
RZ=$(ls $T/rout/diag-*.zip | head -n1); if unzip -Z1 "$RZ" | grep -q "^saves/"; then echo "FAIL: saves still in the oversized bundle"; exit 1; fi
unzip -p "$RZ" info.txt | grep -q "left out"; rm -f $BIGDIR/bigfile
echo "--- 7f. game status on the PC mock (folder presence; FFSM_PC_UPDATES marks an update)"
FFSM_SAVES_DIR=$SV ./cli --status | tee r24.txt; grep -q "^\[.* - $TITLE_ID\]" r24.txt; grep -q "Base installed: YES (Storage: SD Card (PC mock)" r24.txt
grep -q "Update installed: NO" r24.txt
FFSM_PC_UPDATES=$TITLE_ID FFSM_SAVES_DIR=$SV ./cli --status | grep -q "Update installed: YES (Version: 65536)"
FFSM_SAVES_DIR=$T/nosuchdir ./cli --status | tee r25.txt; grep -q "Base installed: NO" r25.txt
echo "--- app log:"; tail -n 4 $A/logs/$APP_ID.log
kill $SRV $RELAY $RELAY500 $RELAY413; echo "ALL UPLOAD TESTS PASSED"'
