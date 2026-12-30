#!/bin/sh
# SPDX-FileCopyrightText: 2026 kaktusdev
# SPDX-License-Identifier: GPL-3.0-or-later
#
# CLI dışa dönük sözleşmesi: çıkış kodları ve sarılan komutun yaşam döngüsü.
#
# Gerçek ikiliyi koşar; uyku engeli logind üzerinden birkaç saniyeliğine
# GERÇEKTEN kurulur. Bitiş eylemi (--end) hiçbir testte KULLANILMAZ: makine
# uyutulmaz/kapatılmaz. logind'e ulaşılamayan ortamda (konteyner, CI) engel
# gerektiren testler atlanır (77 = ctest SKIP_RETURN_CODE).
#
#   sh tests/cli_contract.sh ./build/uykusuz
set -u
BIN=${1:?usage: cli_contract.sh <uykusuz binary>}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
# HOME and the XDG bases live in $WORK: the binary under test neither reads
# nor writes the real home, and talks to no running instance's socket.
mkdir -p "$WORK/home" "$WORK/runtime"
chmod 700 "$WORK/runtime"
export HOME="$WORK/home" XDG_CONFIG_HOME="$WORK/home/.config" \
    XDG_STATE_HOME="$WORK/home/.local/state" XDG_DATA_HOME="$WORK/home/.local/share" \
    XDG_CACHE_HOME="$WORK/home/.cache" XDG_RUNTIME_DIR="$WORK/runtime"
fail=0

check() {   # check <ad> <beklenen> <gerçek>
    if [ "$2" = "$3" ]; then
        echo "ok   - $1"
    else
        echo "FAIL - $1: beklenen $2, gelen $3"
        fail=1
    fi
}

# ---- engel gerektirmeyenler (kullanım hataları = 2) ----
"$BIN" run --bogus >/dev/null 2>&1;            check "bilinmeyen seçenek" 2 $?
"$BIN" run --for >/dev/null 2>&1;              check "eksik değer" 2 $?
"$BIN" run --for 0 >/dev/null 2>&1;            check "--for 0" 2 $?
# The duration and the clock would come from different options.
"$BIN" run --for 2h --until 08:30 >/dev/null 2>&1; check "--for ile --until birlikte" 2 $?
# Two things to wait for: one of them would be silently ignored.
timeout 5 "$BIN" run --pid $$ --name sh >/dev/null 2>&1; check "--pid ile --name birlikte" 2 $?
timeout 5 "$BIN" run --pid $$ -- true >/dev/null 2>&1;   check "--pid ile komut birlikte" 2 $?
timeout 5 "$BIN" run --name sh -- true >/dev/null 2>&1;  check "--name ile komut birlikte" 2 $?
"$BIN" stauts >/dev/null 2>&1;                 check "bilinmeyen komut" 2 $?
"$BIN" run extra >/dev/null 2>&1;              check "run sonrası pozisyonel" 2 $?
# REGRESYON: "uninstall dry-run" (-- unutulmuş) gerçek kaldırma yapıyordu.
"$BIN" install extra </dev/null >/dev/null 2>&1;     check "install sonrası pozisyonel" 2 $?
"$BIN" uninstall dry-run </dev/null >/dev/null 2>&1; check "uninstall sonrası pozisyonel" 2 $?
"$BIN" run --end nap --for 1h >/dev/null 2>&1; check "geçersiz eylem" 2 $?

# Komut satırından gelen metin de terminale kontrol karakteri taşımaz
# (betikler uykusuz'u dış veriyle çağırabilir).
ESC=$(printf '\033')
for args in "run --name a${ESC}[31mb" "run extra${ESC}[2J" "run --pid 9${ESC}]0;x"; do
    # shellcheck disable=SC2086
    out=$("$BIN" $args 2>&1)
    case "$out" in *"$ESC"*) got=esc ;; *) got=clean ;; esac
    check "çıktıda kaçış dizisi yok: $(printf '%s' "$args" | tr -d '\033')" clean "$got"
done

# ---- engel gerektirenler ----
"$BIN" run -- true >/dev/null 2>&1
rc=$?
if [ "$rc" != 0 ]; then
    echo "skip - logind'e ulaşılamıyor (rc=$rc); engel gerektiren testler atlandı"
    [ "$fail" = 0 ] && exit 77
    exit 1
fi

"$BIN" run -- sh -c 'exit 7' >/dev/null 2>&1;  check "sarılan komutun kodu" 7 $?

# --battery-resume is a known switch (pause on battery, resume on AC).
"$BIN" run --battery-resume -- true >/dev/null 2>&1; check "--battery-resume kabul edilir" 0 $?
"$BIN" help 2>&1 | grep -q -- '--battery-resume' && got=yes || got=no
check "yardımda --battery-resume" yes "$got"
# status --json reports `paused` (false: no GUI runs on this throwaway HOME).
"$BIN" status --json 2>/dev/null | grep -q '"paused": *false' && got=yes || got=no
check "status --json paused alanı" yes "$got"
"$BIN" run -- /nonexistent/xyz >/dev/null 2>&1; check "başlatılamayan komut" 127 $?

# REGRESYON: sinyalle ölen komut sinyal numarasını döndürüyordu (SIGTERM=15;
# SIGINT=2 "kullanım hatası" ile çakışır). Kabuk kuralı 128+n.
"$BIN" run -- sh -c 'kill -TERM $$' >/dev/null 2>&1
check "sinyalle ölen komut 128+n" 143 $?

# REGRESYON: uykusuz'a gelen SIGTERM sarılan komutu sessizce öldürüyor ve
# 0 dönüyordu. Artık sinyal komuta iletilir, uykusuz onun koduyla çıkar.
"$BIN" run -- sh -c "trap 'echo got > \"$WORK/marker\"; exit 42' TERM; sleep 10 & wait" \
    >/dev/null 2>&1 &
UP=$!
sleep 1
kill -TERM "$UP"
wait "$UP"
check "SIGTERM komuta iletilir, komutun kodu" 42 $?
[ -f "$WORK/marker" ] && got=yes || got=no
check "komut SIGTERM'i aldı" yes "$got"

# Sarılan komut yokken Ctrl+C/SIGTERM oturumu temiz bitirir (0).
"$BIN" run --for 30s >/dev/null 2>&1 &
UP=$!
sleep 1
kill -INT "$UP"
wait "$UP"
check "SIGINT süreli oturumu bitirir" 0 $?

# İlk sinyal (SIGINT dahil) AYNEN komuta iletilir — "yalnız uykusuz'a"
# gönderilse bile (kill -INT <uykusuz>). Eskiden SIGINT iletilmiyor, komut
# sonsuza dek bekleniyordu.
"$BIN" run -- sh -c 'trap "exit 33" INT; sleep 30 & wait' >/dev/null 2>&1 &
UP=$!
sleep 1
kill -INT "$UP"
wait "$UP"
check "SIGINT komuta iletilir, komutun kodu" 33 $?

# REGRESYON (1.6.2): terminaldeki Ctrl+C çekirdekçe tüm ön plan grubuna,
# yani komuta da gider; uykusuz bunu bir kez daha iletiyordu. Birçok araç
# ikinci Ctrl+C'yi "zorla kapat" sayar. Gerçek pty ile: Ctrl+C komuta TAM BİR
# KEZ ulaşmalı. (Standart sinyaller birikmediği için çift teslim zamanlamaya
# bağlı görünebilir; üç deneme yapılır.)
if command -v python3 >/dev/null 2>&1; then
    cat > "$WORK/count.py" <<'EOF'
import signal, sys, time
n = 0
def h(s, f):
    global n
    n += 1
signal.signal(signal.SIGINT, h)
while n == 0:
    signal.pause()
time.sleep(1)                      # "temizlik" sürerken ikinci sinyal gelir mi
sys.exit(40 + n)
EOF
    cat > "$WORK/pty_ctrlc.py" <<'EOF'
import os, pty, sys, time
binary, child = sys.argv[1], sys.argv[2]
presses = int(sys.argv[3]) if len(sys.argv) > 3 else 1
pid, fd = pty.fork()               # yeni oturum + denetleyen terminal
if pid == 0:
    os.execv(binary, [binary, "run", "--", sys.executable, "-I", child])
time.sleep(1.5)
for _ in range(presses):
    os.write(fd, b"\x03")          # gerçek Ctrl+C: çekirdek ön plan grubuna yollar
    time.sleep(0.5)
end = time.time() + 8
while time.time() < end:
    try:
        if not os.read(fd, 4096):
            break
    except OSError:
        break
_, st = os.waitpid(pid, 0)
print(os.waitstatus_to_exitcode(st))
EOF
    got=""
    for i in 1 2 3; do
        got="$got$(python3 -I "$WORK/pty_ctrlc.py" "$BIN" "$WORK/count.py") "
    done
    check "terminal Ctrl+C komuta tam bir kez ulaşır" "41 41 41 " "$got"

    # Ctrl+C'yi yok sayan komut: ikinci Ctrl+C onu zorla bitirir (128+9).
    printf '%s\n' 'import signal, time' \
        'signal.signal(signal.SIGINT, signal.SIG_IGN)' 'time.sleep(30)' > "$WORK/ignore.py"
    check "ikinci Ctrl+C komutu zorla bitirir" 137 \
        "$(python3 -I "$WORK/pty_ctrlc.py" "$BIN" "$WORK/ignore.py" 2)"
else
    echo "skip - python3 yok; pty Ctrl+C testi atlandı"
fi

# Sinyali yok sayan komut beklenir; ikinci sinyal onu zorla bitirir:
# SIGKILL = 128+9.
"$BIN" run -- sh -c 'trap "" INT; sleep 30 & wait' >/dev/null 2>&1 &
UP=$!
sleep 1
kill -INT "$UP"
sleep 0.5
kill -0 "$UP" 2>/dev/null && alive=yes || alive=no
check "sinyali yok sayan komut beklenir" yes "$alive"
kill -INT "$UP"
wait "$UP"
check "ikinci sinyal komutu zorla bitirir" 137 $?

exit "$fail"
