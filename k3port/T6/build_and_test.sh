#!/bin/bash
# 在 k3 上编译并运行 libk3rt 自测。会话机不要执行本脚本。
# 作者机器：HXTJThinkPad，2026-11-14。脚本已写，未在 k3 上运行。
exec </dev/null

set -u
set -o pipefail

fail() {
  printf 'SELFTEST T6 FAIL: %s\n' "$*" | tee -a "${OUT:-/dev/null}"
  exit 1
}

host=$(hostname 2>/dev/null || echo unknown)
if [ "$host" != "k3" ]; then
  printf 'SELFTEST T6 FAIL: 只在 k3 上运行（当前 hostname=%s）\n' "$host"
  exit 1
fi

ROOT=$(cd "$(dirname "$0")" && pwd)
RES=/opt/oai/k3_port/results
BUILD=$ROOT/build
mkdir -p "$RES" "$BUILD" || fail "不能创建 $RES 或 $BUILD"

STAMP=$(date +%Y%m%d_%H%M%S)
OUT=$RES/T6_selftest_${STAMP}.txt
TAIL_BEFORE=$RES/T6_dmesg_tail_before_${STAMP}.txt
TAIL_AFTER=$RES/T6_dmesg_tail_after_${STAMP}.txt
BEFORE=$RES/T6_dmesg_before_${STAMP}.txt
AFTER=$RES/T6_dmesg_after_${STAMP}.txt
NEWF=$RES/T6_dmesg_new_${STAMP}.txt
BIN=$BUILD/test_k3rt

{
  printf 'machine=%s kernel=%s time=%s cmdline=%s\n' \
    "$(hostname)" "$(uname -r)" "$(date -Iseconds)" "$0"
  printf 'gcc=%s %s\n' "$(gcc -dumpmachine)" "$(gcc -dumpversion)"
} > "$OUT"

if ! gcc -dumpmachine | grep -q riscv64; then
  fail "gcc 不是 riscv64 ($(gcc -dumpmachine))"
fi

MARCH_S=-march=rv64gc
MARCH_V=-march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc
SCALAR_FLAGS="-O2 -std=gnu11 -Wall -Wextra -I$ROOT $MARCH_S \
  -fno-tree-vectorize -fno-tree-loop-vectorize \
  -fno-tree-loop-distribute-patterns -fno-builtin -fno-stack-protector \
  -fno-lto -pthread"
# 不要加 -flto。k3rt.c 和 k3rt_rvv.c 必须分开编译，否则向量指令可能被内联进登记函数。

log() { printf '%s\n' "$*" >> "$OUT"; }

compile_scalar() {
  log "gcc $SCALAR_FLAGS $*"
  # shellcheck disable=SC2086
  gcc $SCALAR_FLAGS "$@" >> "$OUT" 2>&1 || return 1
}

log "compile k3rt.c"
compile_scalar -DK3RT_TEST_HOOKS -c "$ROOT/k3rt.c" -o "$BUILD/k3rt.o" || fail "编译 k3rt.c 失败"
log "compile test_k3rt.c"
compile_scalar -DK3RT_TEST_HOOKS -c "$ROOT/test_k3rt.c" -o "$BUILD/test_k3rt.o" || fail "编译 test_k3rt.c 失败"
log "compile k3rt_rvv.c"
log "gcc -O2 -std=gnu11 -Wall -Wextra -I$ROOT $MARCH_V -fno-stack-protector -fno-lto -DK3RT_TEST_HOOKS -c k3rt_rvv.c"
gcc -O2 -std=gnu11 -Wall -Wextra -I"$ROOT" $MARCH_V -fno-stack-protector -fno-lto \
  -DK3RT_TEST_HOOKS -c "$ROOT/k3rt_rvv.c" -o "$BUILD/k3rt_rvv.o" >> "$OUT" 2>&1 || fail "编译 k3rt_rvv.c 失败"

# 标量对象里不能有向量助记符，也不能调用会走 RVV ifunc 的内存/字符串函数。
VEC_RE='[[:space:]](vsetvli|vsetivli|vsetvl|vle[0-9]|vse[0-9]|vlm\.|vsm\.)([[:space:]]|$)'
MEM_RE='[[:space:]](memcpy|memset|memmove|strlen|strcpy|strncpy|snprintf|sprintf|memcmp)(@|[[:space:]]|$)'

check_scalar_obj() {
  local obj=$1
  local dis=$obj.dis
  objdump -d "$obj" > "$dis" 2>>"$OUT" || fail "objdump 失败: $obj"
  if grep -nE "$VEC_RE" "$dis" > "$BUILD/vec_hits.txt"; then
    cat "$BUILD/vec_hits.txt" >> "$OUT"
    fail "标量对象含向量指令: $obj"
  fi
  if grep -nE "$MEM_RE" "$dis" > "$BUILD/mem_hits.txt"; then
    cat "$BUILD/mem_hits.txt" >> "$OUT"
    fail "标量对象调用了 memcpy/memset/strlen 一类函数: $obj"
  fi
}

check_scalar_obj "$BUILD/k3rt.o"
check_scalar_obj "$BUILD/test_k3rt.o"
objdump -d "$BUILD/k3rt_rvv.o" > "$BUILD/k3rt_rvv.o.dis" 2>>"$OUT" || fail "objdump k3rt_rvv.o 失败"
if ! grep -E '[[:space:]]vset(vli|ivli|vl)[[:space:]]' "$BUILD/k3rt_rvv.o.dis" >/dev/null; then
  fail "k3rt_rvv.o 里没有 vsetvl，-march 可能不对"
fi

log "link $BIN"
gcc -O2 -fno-lto -o "$BIN" \
  "$BUILD/test_k3rt.o" "$BUILD/k3rt.o" "$BUILD/k3rt_rvv.o" \
  -pthread -lrt -Wl,-z,now >> "$OUT" 2>&1 || fail "链接失败"

# 运行前后各留一份 dmesg | tail（默认 10 行），再用更长的窗口做差，避免警告被挤出默认 10 行。
dmesg | tail > "$TAIL_BEFORE" || fail "运行前 dmesg | tail 失败"
dmesg | tail -n 400 > "$BEFORE" || fail "运行前 dmesg 失败"

# 整个进程从 X100 的 cpu4–7 启动。线程自己登记后再进 A100。
# 不用 a100_exec.py：那个启动器会把主线程先放到 A100，负向检查不再成立。
if command -v timeout >/dev/null 2>&1; then
  timeout 90 taskset -c 4-7 "$BIN" >> "$OUT" 2>&1
  rc=$?
else
  taskset -c 4-7 "$BIN" >> "$OUT" 2>&1
  rc=$?
fi

dmesg | tail > "$TAIL_AFTER" || fail "运行后 dmesg | tail 失败（测试退出码 $rc）"
dmesg | tail -n 400 > "$AFTER" || fail "运行后 dmesg 失败（测试退出码 $rc）"
awk 'NR==FNR { a[$0]++; next } { if (a[$0] > 0) a[$0]--; else print }' \
  "$BEFORE" "$AFTER" > "$NEWF" || fail "比较 dmesg 失败"
{
  echo "---- dmesg new lines ----"
  cat "$NEWF"
} >> "$OUT"

nwarn=$(grep -c 'vector has been enabled already' "$NEWF" || true)
nenter=$(grep -E '^A100_ENTER_OK ' "$OUT" | tail -n 1 | awk '{print $2}')
log "dmesg_new_vector_already=${nwarn:-0} A100_ENTER_OK=${nenter:-missing} test_rc=$rc"

if [ "$rc" -eq 124 ]; then
  fail "test_k3rt 超时（90 秒）"
fi
if [ "$rc" -ne 0 ]; then
  fail "test_k3rt 退出码 $rc"
fi
# 2026-11-14 09:43，k3 6.18.3：每个成功登记的新线程都会打印这条，不代表失败。
# 只报告条数，并和测试打印的 A100_ENTER_OK 对照。对不上是 WARN，不判 FAIL。
if [ -z "${nenter:-}" ]; then
  printf 'WARN 测试输出里没有 A100_ENTER_OK，dmesg 新增 %s 条\n' "${nwarn:-0}" | tee -a "$OUT"
elif [ "${nwarn:-0}" != "$nenter" ]; then
  printf 'WARN dmesg 新增 vector has been enabled already %s 条，成功进入 A100 的线程数 %s\n' \
    "${nwarn:-0}" "$nenter" | tee -a "$OUT"
else
  printf 'dmesg_new_vector_already=%s 与 A100_ENTER_OK 一致\n' "${nwarn:-0}" | tee -a "$OUT"
fi
printf 'result=%s\n' "$OUT"
printf 'SELFTEST T6 PASS\n' | tee -a "$OUT"
exit 0
